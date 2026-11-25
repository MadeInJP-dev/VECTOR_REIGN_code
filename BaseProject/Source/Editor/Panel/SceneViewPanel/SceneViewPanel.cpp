#include "SceneViewPanel.h"
#include "Engine/MainEngine.h"
#include "Engine/ECS/Components/Lifecycle/LifecycleTag.h"	// ライフサイクルのフェーズタグ
#include "Engine/Graphics/GraphicsEngine.h"

#include "Engine/Scene/BaseScene/BaseScene.h"
#include "Engine/Scene/SceneManager/SceneManager.h"
#include "Engine/GameObject/ObjectManager/ObjectManager.h"

#include "Engine/ECS/World/World.h"
#include "Editor/EditorCamera/EditorCamera.h"
#include "Editor/Helper/EditorHelper.h"
#include "Application/Components/Transform/LocalTransformComponent.h"
#include "Application/Components/Transform/WorldMatrixComponent.h"
#include "Engine/ECS/Components/HierarchyComponent.h"
#include "Engine/ECS/Components/GUIDComponent.h"
#include "Engine/ECS/Components/TransientTag.h"

// HUD表示に使うコンポーネント群(オフセット・パーティクルの発生方向など)
#include "Application/Components/Transform/FollowAnimationNodeComponent.h"
#include "Application/Components/Effect/BoosterEffectComponent.h"
#include "Application/Components/Camera/CameraFocusTargetComponent.h"
#include "Application/Components/Movement/LookAngleComponent.h"
#include "Application/Components/Camera/TPSFollowComponent.h"
#include "Application/Components/Camera/FollowTargetComponent.h"

// 物理空間(PhysicsWorld)は使わない。エディターでは当たり判定の有無に関わらず、
// 描画メッシュのAABBに対して直接レイ判定してエンティティを選択する。
// (レイと AABB 判定は Math 側のもの。当たり判定の実装には依存しない)

#include "Engine/Resource/Manager/ResourceManager/ResourceManager.h"
#include "Engine/Resource/Data/Model/Model.h"
#include "Engine/Resource/Data/Model/Mesh/Mesh.h"
#include "Application/Components/Render/ModelComponent.h"

#include "Engine/GameObject/BaseObject/BaseObject.h"
#include "Application/Object/UI/Core/UIBase.h"	// Objects を開いている間は UI をクリックで選ぶ
#include "Application/Object/UI/Manager/UIManager.h"	// 手前からの並び(当たり判定と同じ)

namespace Editor
{
	void Editor::SceneViewPanel::OnDrawImGui(EditorContext& a_editContext)
	{
		// クリックとギズモの相手を決める(一覧はこのパネルより先に描かれている)
		a_editContext.ResolveSceneViewTarget();

		// メニューバー(カメラ)
		DrawMenuBar(a_editContext);

		// ワールド取得
		Engine::ECS::World* _pWorld = a_editContext.pServices->pSceneManager->RefWorld();
		if (!_pWorld) return;

		// 現在の最終出力テクスチャを取得
		// ウィンドウの Begin / End は PanelManager が持っている。
		// ここで End を呼ぶと1つ多く閉じることになるので、抜けるだけにすること
		auto* _pGE = MainEngine::Instance().RefGraphicsEngine();
		if (!_pGE) return;

		// 画面に出るカメラが描いた絵をそのまま出す。
		// パイプラインを持つカメラが1台も居なければ何も描かれていない
		const auto* _pTex = _pGE->GetCameraPipelines()->GetPresentTexture();
		if (!_pTex)
		{
			Engine::EditorField::HelpText("画面に出るカメラに描画構成(RenderingPipelineAsset)が設定されていません");
			return;
		}

		// テクスチャの描画 : 実際に描画した範囲も取得
		auto _gpuHandle = EditorHelper::GetImGuiTexHandle(_pTex->GetImGuiSRV());
		// 表示アスペクトは実解像度(カメラ/アンプロジェクトが使う windowWidth/Height)に合わせる。
		// ここがずれるとスクリーン→ゲーム座標のスケールが X/Y で食い違い、ピッキングが横方向にずれる。
		const auto* _pGraphicsEngine = a_editContext.pServices->pMainEngine->RefGraphicsEngine();
		ImVec2 _actualRenderSize = EditorHelper::DrawSRVView(
			_gpuHandle,
			static_cast<float>(_pGraphicsEngine->GetRenderWidth()),
			static_cast<float>(_pGraphicsEngine->GetRenderHeight()));
		ImVec2 _imageMin = ImGui::GetItemRectMin();   // 画像の実際の左上(スクリーン絶対座標)

		// フリーカメラへホバー状態を渡す。
		// 右クリックの開始位置がこのパネル内の時だけカメラ操作を始めるための判定。
		if (auto* _pEditorCam = a_editContext.pEditorCamera)
		{
			_pEditorCam->SetViewportHovered(ImGui::IsWindowHovered(ImGuiHoveredFlags_ChildWindows));
		}

		//------------------------------------------------------------------
		// クリックとギズモの相手は、開いている一覧(Entities / Objects)で決める
		//
		// UI はエンティティの描画メッシュと画面で重なるので、両方を受け付けると
		// UI やそのハンドルを押したつもりでもエンティティに吸われてしまう
		//------------------------------------------------------------------
		if (a_editContext.eSceneViewTarget == ESceneViewTarget::GameObject)
		{
			// ハンドルを先に置く : 掴んだクリックを選び直しに使わないため
			GameObjectGizmoDraw(_imageMin, _actualRenderSize, a_editContext);

			// シーンビュー上で UI をクリックした際に選択する
			SelectObjectForMouse(a_editContext, _imageMin, _actualRenderSize);
			return;
		}

		// シーンビュー上でエンティティをクリックした際に選択する
		SelectEntityForMouse(a_editContext,_pWorld, _imageMin,_actualRenderSize);

		// エンティティコピー(Ctrl+C / Ctrl+V)
		CopyEntities(a_editContext, _pWorld);

		// ギズモはプライマリ選択(選択リストの先頭)に出し、
		// 動かした分は選択中の全エンティティへ適用する
		GuizmoDraw(_imageMin, _actualRenderSize, a_editContext, _pWorld);
	}

	void SceneViewPanel::SelectObjectForMouse(EditorContext& a_editContext, const ImVec2& a_pos, const ImVec2& a_rect)
	{
		// このパネル上にカーソルがあり、左クリックした瞬間だけ判定する
		if (!ImGui::IsWindowHovered(ImGuiHoveredFlags_ChildWindows)) return;
		if (!ImGui::IsMouseClicked(ImGuiMouseButton_Left)) return;

		// ハンドル(GameObjectGizmoDraw が置いたボタン)を掴んだクリックは移動操作
		if (ImGui::IsAnyItemActive()) return;

		auto* _pManager = a_editContext.pServices->pSceneManager->RefObjectManager();
		if (!_pManager) return;

		// 画像左上を基準にしたマウス座標を、UI のピクセル座標(描画解像度)へ直す
		if (a_rect.x <= 0.0f || a_rect.y <= 0.0f) return;
		const auto* _pGraphicsEngine = a_editContext.pServices->pMainEngine->RefGraphicsEngine();
		const ImVec2 _mousePos = ImGui::GetMousePos();
		const Math::Vector2 _uiPos = {
			(_mousePos.x - a_pos.x) * (static_cast<float>(_pGraphicsEngine->GetRenderWidth()) / a_rect.x),
			(_mousePos.y - a_pos.y) * (static_cast<float>(_pGraphicsEngine->GetRenderHeight()) / a_rect.y)
		};

		//------------------------------------------------------------------
		// 一番手前の UI を選ぶ
		//
		// 並びは UIManager の手前から(描画と同じ : 画面での Z順が大きいほど手前、
		// 同じ値ならヒエラルキーで後に回る = 後に描かれるほう)。カーソルの当たり判定と同じ並びを見る。
		// 子は親の Z順に足し算で乗るので、親と子が重なっていれば子が選ばれる
		//------------------------------------------------------------------
		const Engine::GameObject::ObjectContext& _context = _pManager->RefObjectContext();
		Engine::ECS::World* _pWorld = a_editContext.pServices->pSceneManager->RefWorld();
		if (!_pWorld || !_pWorld->HasResource<App::Object::UIManager>()) return;

		std::vector<App::Object::UIBase*> _frontToBack = {};
		_pWorld->GetResource<App::Object::UIManager>().CollectFrontToBack(_frontToBack);

		App::Object::UIBase* _pPicked = nullptr;
		for (App::Object::UIBase* _pUI : _frontToBack)
		{
			if (!_pUI->IsPickedAt(_context, _uiPos)) continue;

			_pPicked = _pUI;
			break;
		}

		// 何も無いところを押したときは選択を変えない(エンティティと同じ)
		if (_pPicked) a_editContext.SelectGameObject(_pPicked);
	}
	void SceneViewPanel::SelectEntityForMouse(EditorContext& a_editContext, Engine::ECS::World* a_pWorld, const ImVec2& a_pos, const ImVec2& a_rect)
	{
		// カメラ・ワールドがなければ機能しない
		if (!a_editContext.pEditorCamera) return;
		if (!a_pWorld) return;

		// このパネル上にカーソルがあり、左クリックした瞬間だけ判定する
		// (毎フレーム判定すると選択が固定されて解除できなくなるため)
		if (!ImGui::IsWindowHovered(ImGuiHoveredFlags_ChildWindows)) return;
		if (!ImGui::IsMouseClicked(ImGuiMouseButton_Left)) return;

		// ギズモ操作中/ギズモ上のクリックは移動操作なので選択には使わない
		if (ImGuizmo::IsUsing() || ImGuizmo::IsOver()) return;

		// スクリーン情報取得
		const auto* _pGraphicsEngine = a_editContext.pServices->pMainEngine->RefGraphicsEngine();

		// 画像左上を基準にしたローカルマウス座標
		ImVec2 _mousePos = ImGui::GetMousePos();
		Math::Vector2 _localMouse = {};
		_localMouse.x = _mousePos.x - a_pos.x;
		_localMouse.y = _mousePos.y - a_pos.y;

		// 表示サイズ → レンダーターゲット解像度へスケール
		if (a_rect.x <= 0.0f || a_rect.y <= 0.0f) return;
		Math::Vector2 _gameMouse = {};
		_gameMouse.x = _localMouse.x * (static_cast<float>(_pGraphicsEngine->GetRenderWidth())  / a_rect.x);
		_gameMouse.y = _localMouse.y * (static_cast<float>(_pGraphicsEngine->GetRenderHeight()) / a_rect.y);

		// スクリーン座標からワールド空間のレイを作成
		Math::Ray _ray = a_editContext.pEditorCamera->ScreenPointToRay(_gameMouse);

		// 物理空間を使わず、描画エンティティを直接ピッキングする
		Engine::ECS::Entity _picked = PickEntityByRay(a_pWorld, _ray);
		if (_picked != Engine::ECS::Limits::INVALID_ENTITY)
		{
			// LCtrl押下中は追加選択(再クリックで解除)、押していなければ単体選択に切り替わる
			a_editContext.SelectEntity(_picked, a_editContext.m_isSelecting);
		}
	}
	Engine::ECS::Entity SceneViewPanel::PickEntityByRay(Engine::ECS::World* a_pWorld, const Math::Ray& a_ray)
	{
		Engine::ECS::Entity _picked = Engine::ECS::Limits::INVALID_ENTITY;
		if (!a_pWorld) return _picked;

		// 描画メッシュの実体はワールドのサービスから引く
		const auto& _resourceManager = *a_pWorld->RefEngineServices()->pResourceManager;

		// レイ方向を正規化しておく(AABB判定は単位ベクトルを前提にしている)
		Math::Ray _ray = a_ray;
		{
			Math::Vector3 _dir(_ray.direction);
			if (_dir.LengthSquared() < 1e-12f) return _picked;
			_dir.Normalize();
			_ray.direction = _dir;
		}

		// これまでに見つかった最も手前のヒット距離
		float _closest = _ray.maxDistance;

		// ModelComponent と WorldMatrixComponent を持つ全エンティティを走査し、
		// AABBで枝刈りしたうえで描画メッシュの三角形とレイを厳密判定する。
		// 物理空間を介さないので、当たり判定を持たないエンティティも選択できる。
		a_pWorld->ForEach<App::Component::ModelComponent, App::Component::WorldMatrixComponent>(
			[&](Engine::ECS::Chunk* a_pChunk, uint32_t a_count,
				App::Component::ModelComponent* a_models, App::Component::WorldMatrixComponent* a_worlds)
			{
				for (uint32_t _i = 0; _i < a_count; ++_i)
				{
					const auto* _pModel = _resourceManager.Get(a_models[_i].handle);
					if (!_pModel) continue;

					// 描画メッシュノードごとに判定
					for (int _nodeIdx : _pModel->GetDrawNodeVec())
					{
						const Engine::Resource::Node& _node = _pModel->GetOriginalNodeVec()[_nodeIdx];

						// ノード変換をインスタンスのワールドへ重ねる
						const Math::Matrix _meshWorld =
							_node.worldTransform * a_worlds[_i].worldMat;

						for (int _meshIdx : _node.meshIndices)
						{
							if (_meshIdx < 0) continue;
							const auto* _pMesh = _pModel->GetMesh(Engine::Resource::MeshIndex(static_cast<uint16_t>(_meshIdx)));
							if (!_pMesh) continue;

							// --- ブロードフェーズ ---
							// まずワールドAABBで大まかに枝刈りし、無関係なメッシュの三角形走査を省く。
							// BoundingBox::Transform / TriangleTests は SIMD の型しか受けないので、
							// ここから下だけ積んだものを使い回す
							const DirectX::XMMATRIX _meshWorldSimd = Math::DX::Load(_meshWorld);

							DirectX::BoundingBox _worldBox;
							_pMesh->GetMetaData().aabb.Transform(_worldBox, _meshWorldSimd);
							float _boxDist = 0.0f;
							if (!Math::DX::IntersectsRayAABB(_ray, _worldBox, _boxDist)) continue;
							if (_boxDist > _closest) continue;	// 既に手前で当たっていれば不要

							// --- ナローフェーズ ---
							// 描画メッシュの三角形とレイを厳密判定する(当たり判定メッシュは使わない)。
							// 頂点をワールドへ変換し、ワールド空間のレイでそのまま交差を取る。
							const auto& _verts = _pMesh->GetVertexVec();
							const auto& _faces = _pMesh->GetFaceVec();
							const size_t _vertCount = _verts.size();

							const DirectX::XMVECTOR _ro = Math::DX::Load(_ray.origin);
							const DirectX::XMVECTOR _rd = Math::DX::Load(_ray.direction);	// 正規化済み

							for (const auto& _f : _faces)
							{
								// 不正インデックス保護
								if (_f.idx[0] >= _vertCount || _f.idx[1] >= _vertCount || _f.idx[2] >= _vertCount) continue;

								const DirectX::XMVECTOR _p0 = DirectX::XMVector3TransformCoord(Math::DX::Load(_verts[_f.idx[0]].pos), _meshWorldSimd);
								const DirectX::XMVECTOR _p1 = DirectX::XMVector3TransformCoord(Math::DX::Load(_verts[_f.idx[1]].pos), _meshWorldSimd);
								const DirectX::XMVECTOR _p2 = DirectX::XMVector3TransformCoord(Math::DX::Load(_verts[_f.idx[2]].pos), _meshWorldSimd);

								float _t = 0.0f;
								if (DirectX::TriangleTests::Intersects(_ro, _rd, _p0, _p1, _p2, _t))
								{
									// レイ方向は単位ベクトルなので _t はワールド距離
									if (_t >= 0.0f && _t < _closest)
									{
										_closest = _t;
										_picked = a_pChunk->entityData[_i];
									}
								}
							}
						}
					}
				}
			}
		);

		return _picked;
	}
	void SceneViewPanel::GuizmoDraw(const ImVec2& a_pos, const ImVec2& a_rect, EditorContext& a_editContext, Engine::ECS::World* a_pWorld)
	{
		// 現在のウィンドウの描画リストにギズモを追加するよう指示
		ImGuizmo::SetDrawlist();

		// ギズモの操作・描画領域を、テクスチャの領域にぴったり合わせる
		ImGuizmo::SetRect(a_pos.x, a_pos.y, a_rect.x, a_rect.y);

		if (!a_pWorld) return;

		// ギズモを出す基準はプライマリ選択(選択リストの先頭)
		const ECS::Entity _primaryEntity = a_editContext.GetPrimaryEntity();
		if (_primaryEntity == ECS::Limits::INVALID_ENTITY) return;

		// オフセットやパーティクル方向のHUDは、
		// トランスフォームを持たないエンティティでも出したいのでギズモより先に描く。
		DrawEntityHUD(a_pos, a_rect, _primaryEntity, a_pWorld);

		// トランスフォームを持っているかチェック
		if (!a_pWorld->HasComponent<App::Component::LocalTransformComponent>(_primaryEntity)) return;

		// 取得
		auto* _pTrsComp = a_pWorld->RefData<App::Component::LocalTransformComponent>(_primaryEntity);
		if (!_pTrsComp) return;

		auto* _pWorldComp = a_pWorld->RefData<App::Component::WorldMatrixComponent>(_primaryEntity);
		if (!_pWorldComp) return;

		// 現在のカメラ行列を取得
		auto* _pGE = Engine::MainEngine::Instance().RefGraphicsEngine();
		if (!_pGE) return;
		const auto& _camData = _pGE->GetSceneView()->GetCPUCameraData();

		// Pos/Quat/Scale から 4x4ワールド行列を合成
		// (親を持つ場合、これは親基準のローカル行列)
		const Math::Matrix _mLocal =
			Math::Matrix::CreateTRS(_pTrsComp->pos, _pTrsComp->quat, _pTrsComp->scale);

		// 親のワールド行列を取得する。
		// LocalTransform は親基準なので、そのままギズモへ渡すと親が動いている分だけ
		// ギズモが実際の見た目の位置からずれる。CommitHierarchyWorldMatrixSystem と
		// 同じ world = local * parentWorld で合成してから渡す。
		Math::Matrix _mParent = Math::Matrix::Identity();
		const bool _hasParent = TryGetParentWorldMatrix(a_pWorld, _primaryEntity, _mParent);

		const Math::Matrix _mWorld = _hasParent ? (_mLocal * _mParent) : _mLocal;

		Math::Matrix _worldFloat4x4 = _mWorld;
		float _snapValues[3] = { 1.0f, 1.0f, 1.0f };
		bool _isSnap = ImGui::IsKeyDown(ImGuiKey_LeftCtrl); // Ctrlキーを押している時だけスナップ
		// マニピュレーターの操作
		ImGuizmo::Manipulate(
			&_camData.viewMat._11,
			&_camData.projMat._11,
			ImGuizmo::OPERATION::TRANSLATE,		// 移動モード
			ImGuizmo::MODE::WORLD,				// ワールド座標系
			&_worldFloat4x4._11,				// 操作したい行列（結果もここに入る）
			nullptr,
			_isSnap ? &_snapValues[0] : nullptr		// スナップ値
		);

		// ギズモをドラッグ中ならコンポーネントを更新
		if (ImGuizmo::IsUsing())
		{
			// 移動のみのギズモなので、ワールド空間での平行移動量だけを取り出す。
			// 行列を分解して書き戻す方式だと複数エンティティへ同じ操作を配れないため、
			// 「移動量」に落としてから選択中の各エンティティへ適用する。
			const Math::Vector3 _worldDelta =
				_worldFloat4x4.Translation() - _mWorld.Translation();

			// 動いていないフレームは何もしない(isDirtyを立て続けないため)
			constexpr float MOVE_EPS = 1e-8f;
			if (std::fabs(_worldDelta.x) <= MOVE_EPS &&
				std::fabs(_worldDelta.y) <= MOVE_EPS &&
				std::fabs(_worldDelta.z) <= MOVE_EPS)
			{
				return;
			}

			// 選択中の全エンティティへ同じ移動量を適用する
			for (const ECS::Entity& _entity : a_editContext.selectedEntities)
			{
				if (_entity == ECS::Limits::INVALID_ENTITY) continue;

				// 祖先も一緒に選ばれている場合、親の移動が子へ伝播するので自分では動かさない。
				// (動かすと親の分と自分の分で二重に移動してしまう)
				if (IsAncestorSelected(a_pWorld, a_editContext, _entity)) continue;

				TranslateEntity(a_pWorld, _entity, _worldDelta);
			}
		}
	}

	void SceneViewPanel::TranslateEntity(Engine::ECS::World* a_pWorld, const ECS::Entity& a_entity, const Math::Vector3& a_worldDelta)
	{
		if (!a_pWorld) return;
		if (!a_pWorld->HasComponent<App::Component::LocalTransformComponent>(a_entity)) return;

		auto* _pTrsComp = a_pWorld->RefData<App::Component::LocalTransformComponent>(a_entity);
		if (!_pTrsComp) return;

		// LocalTransform は親基準なので、ワールドの移動量を親空間へ変換してから足す
		Math::Vector3 _localDelta = a_worldDelta;

		Math::Matrix _mParent = Math::Matrix::Identity();
		if (TryGetParentWorldMatrix(a_pWorld, a_entity, _mParent))
		{
			float _det = 0.0f;
			const Math::Matrix _invParent = _mParent.Invert(_det);

			// 親のスケールが0などで逆行列が作れない場合、
			// そのまま書き戻すとローカルがNaNで壊れるので動かさない。
			if (_det == 0.0f) return;

			// 位置ではなく変位なので TransformNormal(平行移動成分を無視)を使う
			_localDelta = Math::Vector3::TransformNormal(a_worldDelta, _invParent);
		}

		_pTrsComp->pos += _localDelta;
		_pTrsComp->isDirty = true;

		// ワールド行列も同フレーム中に追従させる。
		// ここを更新しないと、次のフレームで行列が再計算されるまでギズモとHUDの位置が1フレーム遅れる。
		if (a_pWorld->HasComponent<App::Component::WorldMatrixComponent>(a_entity))
		{
			if (auto* _pWorldComp = a_pWorld->RefData<App::Component::WorldMatrixComponent>(a_entity))
			{
				_pWorldComp->worldMat.SetTranslation(
					_pWorldComp->worldMat.Translation() + a_worldDelta);
			}
		}
	}

	bool SceneViewPanel::IsAncestorSelected(Engine::ECS::World* a_pWorld, const EditorContext& a_editContext, const ECS::Entity& a_entity)
	{
		if (!a_pWorld) return false;

		// 親子関係が万が一循環していても止まらなくならないよう、たどる深さに上限を設ける
		constexpr int MAX_DEPTH = 64;

		ECS::Entity _current = a_entity;
		for (int _i = 0; _i < MAX_DEPTH; ++_i)
		{
			if (!a_pWorld->HasComponent<Engine::ECS::HierarchyComponent>(_current)) return false;

			auto* _pHierarchy = a_pWorld->RefData<Engine::ECS::HierarchyComponent>(_current);
			if (!_pHierarchy) return false;

			_current = _pHierarchy->parentID;
			if (_current == ECS::Limits::INVALID_ENTITY) return false;

			if (a_editContext.IsSelectedEntity(_current)) return true;
		}
		return false;
	}
	bool SceneViewPanel::TryGetParentWorldMatrix(Engine::ECS::World* a_pWorld, const ECS::Entity& a_entity, Math::Matrix& a_outParentMat)
	{
		a_outParentMat = Math::Matrix::Identity();

		if (!a_pWorld) return false;
		if (a_entity == ECS::Limits::INVALID_ENTITY) return false;
		if (!a_pWorld->HasComponent<Engine::ECS::HierarchyComponent>(a_entity)) return false;

		auto* _pHierarchy = a_pWorld->RefData<Engine::ECS::HierarchyComponent>(a_entity);
		if (!_pHierarchy) return false;

		// 親はランタイム側のIDで引く(GUIDはPostDeserializeで解決済み)
		const ECS::Entity _parent = _pHierarchy->parentID;
		if (_parent == ECS::Limits::INVALID_ENTITY) return false;
		if (!a_pWorld->HasComponent<App::Component::WorldMatrixComponent>(_parent)) return false;

		auto* _pParentWorldComp = a_pWorld->RefData<App::Component::WorldMatrixComponent>(_parent);
		if (!_pParentWorldComp) return false;

		a_outParentMat = _pParentWorldComp->worldMat;
		return true;
	}
	void SceneViewPanel::GameObjectGizmoDraw(const ImVec2& a_pos, const ImVec2& a_rect, EditorContext& a_editContext)
	{
		auto* _pObj = a_editContext.pGameObject;
		if (!_pObj) return;

		// オブジェクト側がシングルトンを触らずに済むよう、
		// マネージャーが配っているものと同じ実行コンテキストを渡す
		auto* _pObjManager = a_editContext.pServices->pSceneManager->RefObjectManager();
		if (!_pObjManager) return;

		// シーン切り替えを跨いだ選択が残っていないか、実体を触る前に確かめる
		if (!_pObjManager->IsManaged(_pObj))
		{
			a_editContext.pGameObject = nullptr;
			return;
		}

		// ギズモ描画先とレクトを、シーンビュー画像に合わせる(エンティティ用と同じ設定)
		ImGuizmo::SetDrawlist();
		ImGuizmo::SetRect(a_pos.x, a_pos.y, a_rect.x, a_rect.y);

		// カメラ行列を取得
		auto* _pGE = Engine::MainEngine::Instance().RefGraphicsEngine();
		if (!_pGE) return;
		const auto& _camData = _pGE->GetSceneView()->GetCPUCameraData();

		// オブジェクトへ渡すコンテキストを組む。
		// 具体的な編集方法(3Dギズモ/スクリーン上のハンドル等)は各オブジェクトのDrawGizmoに委ねる。
		GameObject::ObjectGizmoContext _ctx = {};
		_ctx.viewMat = _camData.viewMat;
		_ctx.projMat = _camData.projMat;
		_ctx.viewportPos = { a_pos.x, a_pos.y };
		_ctx.viewportSize = { a_rect.x, a_rect.y };

		_pObj->DrawGizmo(_ctx, _pObjManager->RefObjectContext());
	}
	//======================================================================================
	// シーンビューのメニューバー
	//
	// シーンの開く・保存とデバッグプレイは、どのパネルを見ていても使えるよう
	// いちばん上のメニューバー(MainMenuBar)にある。ここにはこのビューの見え方だけを置く
	//======================================================================================
	void SceneViewPanel::DrawMenuBar(EditorContext& a_editContext)
	{
		if (!ImGui::BeginMenuBar()) return;

		// エディター用フリーカメラの設定
		if (ImGui::BeginMenu("Camera"))
		{
			if (a_editContext.pEditorCamera)
			{
				a_editContext.pEditorCamera->DrawEditUI();
			}
			else
			{
				Engine::EditorField::HelpText("EditorCamera is null");
			}
			ImGui::EndMenu();
		}

		// 今クリックとギズモが相手にしているもの(開いている一覧で切り替わる)
		const bool _isObject = (a_editContext.eSceneViewTarget == ESceneViewTarget::GameObject);
		Engine::EditorField::HelpText("|  Click : %s", _isObject ? "Objects (UI)" : "Entities");
		Engine::EditorField::Tooltip("Entities / Objects の一覧のうち、開いている(最後に触った)ほうを選ぶ・動かす");

		ImGui::EndMenuBar();
	}
	void SceneViewPanel::CopyEntities(EditorContext& a_editContext, Engine::ECS::World* a_pWorld)
	{
		// コピー : LCtr + C で選択中のエンティティをコピー
		if (ImGui::Shortcut(ImGuiMod_Ctrl | ImGuiKey_C))
		{
			CopyToBuffer(a_editContext, a_pWorld);
		}

		// ペースト
		// バッファは消さないので、続けて何度でも貼り付けられる
		if (ImGui::Shortcut(ImGuiMod_Ctrl | ImGuiKey_V))
		{
			PasteFromBuffer(a_pWorld);
		}
	}

	void SceneViewPanel::CopyToBuffer(EditorContext& a_editContext, Engine::ECS::World* a_pWorld)
	{
		m_copyBufferVec.clear();
		if (!a_pWorld) return;

		// 選択中のエンティティとその子孫が対象
		const std::vector<ECS::Entity> _targets = CollectCopyTargets(a_pWorld, a_editContext);
		if (_targets.empty()) return;

		m_copyBufferVec.reserve(_targets.size());

		for (const ECS::Entity& _entity : _targets)
		{
			EntityCopyData _copyData = {};
			_copyData.sig = a_pWorld->GetSignature(_entity);

			// 全コンポーネントのバイト列をそのまま控える。
			// コンポーネントは登録時に trivially copyable を強制しているので memcpy で複製できる。
			for (size_t _typeID = 0; _typeID < _copyData.sig.size(); ++_typeID)
			{
				if (!_copyData.sig.test(_typeID)) continue;

				const auto _compTypeID = static_cast<ECS::ComponentTypeID>(_typeID);

				const uint8_t* _pSrc = a_pWorld->NRefData(_entity, _compTypeID);
				if (!_pSrc) continue;

				const size_t _size = a_pWorld->GetComponentMetaData(_compTypeID).compSize;
				if (_size == 0) continue;

				auto& _buffer = _copyData.dataMap[_compTypeID];
				_buffer.resize(_size);
				std::memcpy(_buffer.data(), _pSrc, _size);
			}

			// 貼り付け時に親子関係を貼り直すため、コピー元のGUIDを覚えておく
			if (a_pWorld->HasComponent<Engine::ECS::GUIDComponent>(_entity))
			{
				if (const auto* _pGUIDComp = a_pWorld->RefData<Engine::ECS::GUIDComponent>(_entity))
				{
					_copyData.srcGUID = _pGUIDComp->guid;
				}
			}

			m_copyBufferVec.push_back(std::move(_copyData));
		}

		ENGINE_LOG("[Scene] エンティティをコピーしました : %d 体", static_cast<int>(m_copyBufferVec.size()));
	}

	void SceneViewPanel::PasteFromBuffer(Engine::ECS::World* a_pWorld)
	{
		if (!a_pWorld) return;
		if (m_copyBufferVec.empty()) return;

		// 貼り付けるたびに新しいGUIDを配る。
		// 親子関係は parentGUID で繋がっているので、
		// 「コピー元のGUID → 今回作るGUID」の対応表を先に作ってから付け替える必要がある。
		std::unordered_map<Core::GUID, Core::GUID> _guidMap = {};
		for (const EntityCopyData& _copyData : m_copyBufferVec)
		{
			if (!_copyData.srcGUID.IsValid()) continue;

			Core::GUID _newGUID = {};
			_newGUID.Create();
			_guidMap.emplace(_copyData.srcGUID, _newGUID);
		}

		const auto _guidTypeID			= a_pWorld->GetCompTypeID<Engine::ECS::GUIDComponent>();
		const auto _hierarchyTypeID		= a_pWorld->GetCompTypeID<Engine::ECS::HierarchyComponent>();
		const auto _localTransformTypeID = a_pWorld->GetCompTypeID<App::Component::LocalTransformComponent>();

		const auto _postDeserializeTypeID	= a_pWorld->GetCompTypeID<Engine::ECS::PostDeserializeTag>();
		const auto _awakeTypeID				= a_pWorld->GetCompTypeID<Engine::ECS::AwakeTag>();
		const auto _startTypeID				= a_pWorld->GetCompTypeID<Engine::ECS::StartTag>();
		const auto _activeTypeID			= a_pWorld->GetCompTypeID<Engine::ECS::ActiveTag>();
		const auto _transientTypeID			= a_pWorld->GetCompTypeID<Engine::ECS::TransientTag>();

		for (const EntityCopyData& _copyData : m_copyBufferVec)
		{
			// バイト列はこの後書き換えるので、バッファ本体ではなくコピーを触る
			// (バッファを残しておくことで何度でも貼り付けられる)
			ECS::Signature _sig = _copyData.sig;
			auto _dataMap = _copyData.dataMap;

			// GUIDは一意でなければならないので、配り直したものへ差し替える
			auto _guidIt = _dataMap.find(_guidTypeID);
			if (_guidIt != _dataMap.end() && _guidIt->second.size() >= sizeof(Engine::ECS::GUIDComponent))
			{
				auto* _pGUIDComp = reinterpret_cast<Engine::ECS::GUIDComponent*>(_guidIt->second.data());

				auto _found = _guidMap.find(_pGUIDComp->guid);
				if (_found != _guidMap.end()) _pGUIDComp->guid = _found->second;
			}

			// 親子関係の貼り直し
			auto _hierarchyIt = _dataMap.find(_hierarchyTypeID);
			if (_hierarchyIt != _dataMap.end() && _hierarchyIt->second.size() >= sizeof(Engine::ECS::HierarchyComponent))
			{
				auto* _pHierarchyComp = reinterpret_cast<Engine::ECS::HierarchyComponent*>(_hierarchyIt->second.data());

				// 親も一緒にコピーされているなら、新しく作られる親の方へ繋ぎ替える。
				// コピー範囲の外にいる親はそのままなので、コピー元の兄弟として生成される。
				auto _found = _guidMap.find(_pHierarchyComp->parentGUID);
				if (_found != _guidMap.end()) _pHierarchyComp->parentGUID = _found->second;

				// ランタイム用のIDは PostDeserialize 以降で貼り直されるので、ここでは無効化しておく
				_pHierarchyComp->parentID = ECS::Limits::INVALID_ENTITY;
			}

			// 親が変わっている可能性があるので、ワールド行列は必ず作り直させる
			auto _transformIt = _dataMap.find(_localTransformTypeID);
			if (_transformIt != _dataMap.end() && _transformIt->second.size() >= sizeof(App::Component::LocalTransformComponent))
			{
				reinterpret_cast<App::Component::LocalTransformComponent*>(_transformIt->second.data())->isDirty = true;
			}

			// 生成直後に初期化フェーズを通す。
			// PostDeserialize → Awake → Start → Active と遷移する間に
			// GUID解決・親子リンク・リソース確保などが走るので、
			// コピー元が持っていたフェーズタグは落としておく。
			_sig.set(_postDeserializeTypeID);
			_sig.reset(_awakeTypeID);
			_sig.reset(_startTypeID);
			_sig.reset(_activeTypeID);

			// 手で貼り付けたものはシーンの一部として保存する。
			// スポナーが出したもの(TransientTag)をコピーしても、貼った側は保存されるようにする
			if (_transientTypeID != ECS::Limits::INVALID_COMPONENTTYPEID) _sig.reset(_transientTypeID);

			a_pWorld->ReserveCreateEntityWithData(_sig, std::move(_dataMap));
		}

		ENGINE_LOG("[Scene] エンティティを貼り付けました : %d 体", static_cast<int>(m_copyBufferVec.size()));
	}

	std::vector<Engine::ECS::Entity> SceneViewPanel::CollectCopyTargets(Engine::ECS::World* a_pWorld, const EditorContext& a_editContext)
	{
		std::vector<ECS::Entity> _targets = {};
		if (!a_pWorld) return _targets;

		// 「親 → 子リスト」の対応表を一度だけ作る。
		// 子をたどるたびに全エンティティを舐め直さないため。
		std::unordered_map<ECS::Entity, std::vector<ECS::Entity>> _childMap = {};
		a_pWorld->ForEach<Engine::ECS::HierarchyComponent>(
			[&_childMap]
			(
				ECS::Chunk* a_pChunk,
				uint32_t a_count,
				Engine::ECS::HierarchyComponent* a_hierarchyArray
				)
			{
				for (uint32_t _i = 0; _i < a_count; ++_i)
				{
					const ECS::Entity _parent = a_hierarchyArray[_i].parentID;
					if (_parent == ECS::Limits::INVALID_ENTITY) continue;

					_childMap[_parent].push_back(a_pChunk->entityData[_i]);
				}
			}
		);

		// 選択中のエンティティを起点に子孫をたどって集める
		std::vector<ECS::Entity> _stack = {};
		for (const ECS::Entity& _entity : a_editContext.selectedEntities)
		{
			if (_entity == ECS::Limits::INVALID_ENTITY) continue;
			_stack.push_back(_entity);
		}

		std::unordered_set<ECS::Entity> _visited = {};
		while (!_stack.empty())
		{
			const ECS::Entity _entity = _stack.back();
			_stack.pop_back();

			// 親と子を同時に選んでいた場合などの重複はここで弾かれる。
			// 循環参照があっても訪問済みで止まるので無限ループにはならない。
			if (!_visited.insert(_entity).second) continue;

			_targets.push_back(_entity);

			auto _it = _childMap.find(_entity);
			if (_it == _childMap.end()) continue;

			for (const ECS::Entity& _child : _it->second)
			{
				_stack.push_back(_child);
			}
		}

		return _targets;
	}
}