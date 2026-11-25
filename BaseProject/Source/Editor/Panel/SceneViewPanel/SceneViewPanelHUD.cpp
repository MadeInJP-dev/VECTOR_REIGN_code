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

//==========================================================================================
// SceneViewPanel の HUD : 選んでいるエンティティの親子・オフセット・カメラの関係を、
// シーンビューの画像の上へ点・線・矢印で描く
//==========================================================================================
namespace Editor
{
	namespace
	{
		//======================================================================================
		// シーンビュー画像の上へ、ワールド座標の点・線・矢印を直接描くためのヘルパー。
		//
		// ImGuizmo に渡しているのと同じ矩形(画像の左上と表示サイズ)を基準にするので、
		// ギズモと表示位置がずれない。ImDrawList へ描くだけなので描画パスには一切触らない。
		//======================================================================================
		struct HudPainter
		{
			Math::Matrix		viewProj	= Math::Matrix::Identity();
			ImVec2				origin		= {};		// 画像左上(スクリーン絶対座標)
			ImVec2				size		= {};		// 画像の表示サイズ
			ImDrawList*			pDrawList	= nullptr;

			//----------------------------------------------------------------------------------
			// ワールド座標 → シーンビュー画像上のスクリーン座標。
			// カメラの後ろ(w<=0)にある点は描けないので false を返す。
			//----------------------------------------------------------------------------------
			bool ToScreen(const Math::Vector3& a_world, ImVec2& a_out) const
			{
				// w で割る必要があるので、4成分のまま受け取る
				const Math::Vector4 _clip = Math::Vector4::Transform(a_world, viewProj);

				const float _w = _clip.w;
				if (_w <= 1e-4f) return false;

				const float _ndcX = _clip.x / _w;
				const float _ndcY = _clip.y / _w;

				a_out.x = origin.x + (_ndcX * 0.5f + 0.5f) * size.x;
				a_out.y = origin.y + (1.0f - (_ndcY * 0.5f + 0.5f)) * size.y;
				return true;
			}

			//----------------------------------------------------------------------------------
			// 位置を示す丸+十字のマーカー。ラベルを渡すと右下に文字を添える。
			//----------------------------------------------------------------------------------
			void Marker(const Math::Vector3& a_world, ImU32 a_col, const char* a_label, float a_radius = 5.0f) const
			{
				ImVec2 _sp;
				if (!ToScreen(a_world, _sp)) return;

				pDrawList->AddCircle(_sp, a_radius, a_col, 12, 1.5f);
				pDrawList->AddLine(ImVec2(_sp.x - a_radius * 2.0f, _sp.y), ImVec2(_sp.x + a_radius * 2.0f, _sp.y), a_col, 1.0f);
				pDrawList->AddLine(ImVec2(_sp.x, _sp.y - a_radius * 2.0f), ImVec2(_sp.x, _sp.y + a_radius * 2.0f), a_col, 1.0f);

				if (a_label && a_label[0] != '\0')
				{
					// 背景色の上でも読めるよう、黒を1pxずらして敷いてから本体を描く
					const ImVec2 _textPos(_sp.x + a_radius * 2.0f + 2.0f, _sp.y + 2.0f);
					pDrawList->AddText(ImVec2(_textPos.x + 1.0f, _textPos.y + 1.0f), IM_COL32(0, 0, 0, 200), a_label);
					pDrawList->AddText(_textPos, a_col, a_label);
				}
			}

			//----------------------------------------------------------------------------------
			// ワールド空間の線分。どちらかの端がカメラ後ろなら描かない。
			//----------------------------------------------------------------------------------
			void Line(const Math::Vector3& a_from, const Math::Vector3& a_to, ImU32 a_col, float a_thickness = 1.5f) const
			{
				ImVec2 _a, _b;
				if (!ToScreen(a_from, _a)) return;
				if (!ToScreen(a_to, _b)) return;
				pDrawList->AddLine(_a, _b, a_col, a_thickness);
			}

			//----------------------------------------------------------------------------------
			// 方向を示す矢印。矢じりはスクリーン空間で作るので、向きに関わらず同じ大きさで見える。
			//----------------------------------------------------------------------------------
			void Arrow(const Math::Vector3& a_from, const Math::Vector3& a_dir, float a_length, ImU32 a_col, const char* a_label) const
			{
				const Math::Vector3 _tip = a_from + a_dir * a_length;

				ImVec2 _a, _b;
				if (!ToScreen(a_from, _a)) return;
				if (!ToScreen(_tip, _b)) return;

				pDrawList->AddLine(_a, _b, a_col, 2.0f);

				// スクリーン上での向きから矢じりを作る
				ImVec2 _v(_b.x - _a.x, _b.y - _a.y);
				const float _len = std::sqrt(_v.x * _v.x + _v.y * _v.y);
				if (_len > 1e-3f)
				{
					_v.x /= _len;
					_v.y /= _len;
					const ImVec2 _n(-_v.y, _v.x);
					const float _head = 10.0f;
					const ImVec2 _p1(_b.x - _v.x * _head + _n.x * _head * 0.5f, _b.y - _v.y * _head + _n.y * _head * 0.5f);
					const ImVec2 _p2(_b.x - _v.x * _head - _n.x * _head * 0.5f, _b.y - _v.y * _head - _n.y * _head * 0.5f);
					pDrawList->AddTriangleFilled(_b, _p1, _p2, a_col);
				}

				if (a_label && a_label[0] != '\0')
				{
					pDrawList->AddText(ImVec2(_b.x + 7.0f, _b.y + 1.0f), IM_COL32(0, 0, 0, 200), a_label);
					pDrawList->AddText(ImVec2(_b.x + 6.0f, _b.y), a_col, a_label);
				}
			}

			//----------------------------------------------------------------------------------
			// 指定軸を法線とする円。半径のばらつきなどを見せるのに使う。
			//----------------------------------------------------------------------------------
			void Circle(const Math::Vector3& a_center, const Math::Vector3& a_axis, float a_radius, ImU32 a_col) const
			{
				if (a_radius <= 0.0f) return;

				Math::Vector3 _u, _v;
				MakeBasis(a_axis, _u, _v);

				constexpr int SEGMENTS = 24;
				ImVec2 _prev;
				bool _hasPrev = false;
				for (int _i = 0; _i <= SEGMENTS; ++_i)
				{
					const float _rad = DirectX::XM_2PI * static_cast<float>(_i) / static_cast<float>(SEGMENTS);
					const Math::Vector3 _p = a_center + (_u * std::cos(_rad) + _v * std::sin(_rad)) * a_radius;

					ImVec2 _sp;
					if (!ToScreen(_p, _sp)) { _hasPrev = false; continue; }
					if (_hasPrev) pDrawList->AddLine(_prev, _sp, a_col, 1.0f);
					_prev = _sp;
					_hasPrev = true;
				}
			}

			//----------------------------------------------------------------------------------
			// 発生方向の拡散角を示すコーン(母線 + 底面の円)。
			//----------------------------------------------------------------------------------
			void Cone(const Math::Vector3& a_apex, const Math::Vector3& a_dir, float a_length, float a_angleDeg, ImU32 a_col) const
			{
				if (a_angleDeg <= 0.0f || a_length <= 0.0f) return;

				// 90度以上は円錐にならないので描画上の上限を設ける
				const float _angle = DirectX::XMConvertToRadians(std::min(a_angleDeg, 89.0f));
				const float _radius = a_length * std::tan(_angle);
				const Math::Vector3 _center = a_apex + a_dir * a_length;

				Math::Vector3 _u, _v;
				MakeBasis(a_dir, _u, _v);

				// 母線(4本だけ描いて円錐と分かる程度に留める)
				constexpr int LINES = 4;
				for (int _i = 0; _i < LINES; ++_i)
				{
					const float _rad = DirectX::XM_2PI * static_cast<float>(_i) / static_cast<float>(LINES);
					Line(a_apex, _center + (_u * std::cos(_rad) + _v * std::sin(_rad)) * _radius, a_col, 1.0f);
				}

				Circle(_center, a_dir, _radius, a_col);
			}

		private:

			//----------------------------------------------------------------------------------
			// 軸に直交する正規直交基底を作る。軸と平行にならない参照ベクトルを選ぶ。
			//----------------------------------------------------------------------------------
			static void MakeBasis(const Math::Vector3& a_axis, Math::Vector3& a_outU, Math::Vector3& a_outV)
			{
				Math::Vector3 _axis = a_axis;
				if (_axis.LengthSquared() < 1e-8f) _axis = Math::Vector3(0.0f, 0.0f, 1.0f);
				_axis.Normalize();

				const Math::Vector3 _ref = (std::fabs(_axis.y) > 0.99f)
					? Math::Vector3(1.0f, 0.0f, 0.0f)
					: Math::Vector3(0.0f, 1.0f, 0.0f);

				a_outU = _axis.Cross(_ref);
				a_outU.Normalize();
				a_outV = _axis.Cross(a_outU);
				a_outV.Normalize();
			}
		};

		// HUDの色分け(用途ごとに色を固定しておくと画面上で見分けやすい)
		constexpr ImU32 HUD_COL_PARENT		= IM_COL32(120, 200, 255, 255);	// 親子関係
		constexpr ImU32 HUD_COL_OFFSET		= IM_COL32(255, 200, 90, 255);	// 各種オフセット
		constexpr ImU32 HUD_COL_PARTICLE	= IM_COL32(120, 255, 160, 255);	// パーティクル発生源
		constexpr ImU32 HUD_COL_CAMERA		= IM_COL32(255, 130, 200, 255);	// カメラ関連

		//==================================================================================
		// 基準になるワールド行列
		// ワールド行列を持たないエンティティでもオフセットは見せたいので、
		// その場合は LocalTransform から組む(親を持たないものと同じ扱いになる)。
		//==================================================================================
		Math::Matrix GetHudBaseMatrix(Engine::ECS::World* a_pWorld, const ECS::Entity& a_entity)
		{
			Math::Matrix _world = Math::Matrix::Identity();
			if (a_pWorld->HasComponent<App::Component::WorldMatrixComponent>(a_entity))
			{
				if (auto* _pWorldComp = a_pWorld->RefData<App::Component::WorldMatrixComponent>(a_entity))
				{
					_world = Math::Matrix(_pWorldComp->worldMat);
				}
			}
			else if (a_pWorld->HasComponent<App::Component::LocalTransformComponent>(a_entity))
			{
				if (auto* _pTrsComp = a_pWorld->RefData<App::Component::LocalTransformComponent>(a_entity))
				{
					_world = Math::Matrix::CreateTRS(_pTrsComp->pos, _pTrsComp->quat, _pTrsComp->scale);
				}
			}

			return _world;
		}

		//==================================================================================
		// アニメーションノード追従のオフセット
		// FollowAnimationNodeSystem は local = offsetMat * nodeMat を書き込むので、
		// 逆に world へ offsetMat の逆行列を掛ければ追従元のノード位置が求まる。
		// (ノードポーズ配列を引かなくてよいので、エディター側だけで完結する)
		//==================================================================================
		void DrawHudNodeOffset(HudPainter& a_hud, Engine::ECS::World* a_pWorld, const ECS::Entity& a_entity, const Math::Matrix& a_world, const Math::Vector3& a_originPos)
		{
			if (a_pWorld->HasComponent<App::Component::FollowAnimationNodeComponent>(a_entity))
			{
				if (auto* _pFollowNode = a_pWorld->RefData<App::Component::FollowAnimationNodeComponent>(a_entity))
				{
					// FollowAnimationNodeSystem と同じ並び(回転→拡縮→平行移動)で組む
					const Math::Matrix _offsetMat =
						Math::Matrix::CreateFromQuaternion(_pFollowNode->offsetRotation) *
						Math::Matrix::CreateScale(_pFollowNode->offsetScale) *
						Math::Matrix::CreateTranslation(_pFollowNode->offsetPosition);

					// offsetScale が 0 だと逆行列を作れないので、その時はノード位置を出さない
					float _det = 0.0f;
					const Math::Matrix _invOffset = _offsetMat.Invert(_det);
					if (_det != 0.0f)
					{
						const Math::Vector3 _nodePos = (_invOffset * a_world).Translation();
						a_hud.Marker(_nodePos, HUD_COL_OFFSET, "Node", 4.0f);
						a_hud.Line(_nodePos, a_originPos, HUD_COL_OFFSET, 1.5f);
						a_hud.Marker(a_originPos, HUD_COL_OFFSET, "NodeOffset", 5.0f);
					}
				}
			}
		}

		//==================================================================================
		// ブースターの噴射口と噴射の向き
		// BoosterEffectSystem はエフェクトの置き場を posOffset / emitDir へ置く
		// (パーツの位置・向きはその置き場から見た相対)。
		// ここで見えている矢印が、パーツの +Z が向く先になる。
		//==================================================================================
		void DrawHudBooster(HudPainter& a_hud, Engine::ECS::World* a_pWorld, const ECS::Entity& a_entity, const Math::Matrix& a_world, const Math::Vector3& a_originPos)
		{
			if (a_pWorld->HasComponent<App::Component::BoosterEffectComponent>(a_entity))
			{
				if (auto* _pBooster = a_pWorld->RefData<App::Component::BoosterEffectComponent>(a_entity))
				{
					const Math::Vector3 _emitPos = Math::Vector3::Transform(Math::Vector3(_pBooster->posOffset), a_world);
					Math::Vector3 _emitDir = Math::Vector3::TransformNormal(Math::Vector3(_pBooster->emitDir), a_world);

					// 0 ベクトルなら置き場の向きは変えない(持ち主の +Z のまま出る)
					if (_emitDir.LengthSquared() <= 1e-8f) _emitDir = Math::Vector3(a_world._31, a_world._32, a_world._33);
					if (_emitDir.LengthSquared() > 1e-8f) _emitDir.Normalize();
					else                                  _emitDir = Math::Vector3(0.0f, 0.0f, 1.0f);

					// 矢印の長さは見やすさ優先の固定値
					constexpr float ARROW_LENGTH = 1.5f;

					// オブジェクト本体からどれだけずれた位置で出るのかを線で見せる
					a_hud.Line(a_originPos, _emitPos, HUD_COL_OFFSET, 1.0f);
					a_hud.Marker(_emitPos, HUD_COL_PARTICLE, "Emit", 5.0f);
					a_hud.Arrow(_emitPos, _emitDir, ARROW_LENGTH, HUD_COL_PARTICLE, "EmitDir");
				}
			}
		}

		//==================================================================================
		// カメラの注視点オフセット
		// TPSCameraFollowSystem は offsetPos をカメラ空間(オービット基準)として扱い、
		// 注視点 = ターゲット座標 + オービットで回したオフセット で求める。
		// (左手系なので +X が画面右、+Y が画面上、+Z が視線の奥)
		//
		// オービットは LookAngleComponent の Yaw/Pitch へ追従するので、
		// ここでも同じ角度から回転を組む。機体の姿勢(quat)で回すと、
		// 胴体が視線と別方向を向いている間だけ表示がずれる。
		// LookAngle を持たないエンティティはワールド軸で出す(回転なし)。
		//==================================================================================
		void DrawHudFocusOffset(HudPainter& a_hud, Engine::ECS::World* a_pWorld, const ECS::Entity& a_entity, const Math::Vector3& a_originPos)
		{
			if (a_pWorld->HasComponent<App::Component::CameraFocusTargetComponent>(a_entity))
			{
				if (auto* _pFocus = a_pWorld->RefData<App::Component::CameraFocusTargetComponent>(a_entity))
				{
					Math::Quaternion _orbit = Math::Quaternion::Identity();
					if (a_pWorld->HasComponent<App::Component::LookAngleComponent>(a_entity))
					{
						if (auto* _pLookAng = a_pWorld->RefData<App::Component::LookAngleComponent>(a_entity))
						{
							// 角度は度で保持されている。Vector3 オーバーロードは軸が
							// 入れ替わるのでスカラー版を明示的に使う(TPSCameraFollowSystem と同じ式)。
							_orbit = Math::Quaternion::CreateFromYawPitchRoll(
								DirectX::XMConvertToRadians(_pLookAng->Yaw),
								DirectX::XMConvertToRadians(-_pLookAng->Pitch),
								0.0f);
							_orbit.Normalize();
						}
					}

					const Math::Vector3 _focusPos =
						a_originPos + Math::Vector3::Transform(Math::Vector3(_pFocus->offsetPos), _orbit);
					a_hud.Line(a_originPos, _focusPos, HUD_COL_CAMERA, 1.0f);
					a_hud.Marker(_focusPos, HUD_COL_CAMERA, "FocusOffset", 5.0f);
				}
			}
		}

		//==================================================================================
		// TPSカメラのオフセット
		// y はピボットの高さ、z は引きの距離として使われる(TPSCameraFollowSystem)。
		// 追従ターゲットが引ければピボット位置を、引けなければ自分基準のオフセットを出す。
		//==================================================================================
		void DrawHudTPSOffset(HudPainter& a_hud, Engine::ECS::World* a_pWorld, const ECS::Entity& a_entity, const Math::Vector3& a_originPos)
		{
			if (a_pWorld->HasComponent<App::Component::TPSFollowComponent>(a_entity))
			{
				if (auto* _pFollowComp = a_pWorld->RefData<App::Component::TPSFollowComponent>(a_entity))
				{
					const Math::Vector3 _offset = _pFollowComp->offset;
					ECS::Entity _target = ECS::Limits::INVALID_ENTITY;
					if (a_pWorld->HasComponent<App::Component::FollowTargetComponent>(a_entity))
					{
						if (auto* _pFollow = a_pWorld->RefData<App::Component::FollowTargetComponent>(a_entity))
						{
							_target = _pFollow->target;
						}
					}

					const App::Component::LocalTransformComponent* _pTargetTrs = nullptr;
					if (_target != ECS::Limits::INVALID_ENTITY &&
						a_pWorld->HasComponent<App::Component::LocalTransformComponent>(_target))
					{
						_pTargetTrs = a_pWorld->RefData<App::Component::LocalTransformComponent>(_target);
					}

					if (_pTargetTrs)
					{
						// ピボット = ターゲット座標 + 上方向 * y
						const Math::Vector3 _pivot =
							Math::Vector3(_pTargetTrs->pos) + Math::Vector3::Up() * _offset.y;

						a_hud.Marker(_pivot, HUD_COL_CAMERA, "TPS Pivot", 5.0f);
						// ピボットから現在のカメラ位置まで。ここの長さが実際の引き量になる。
						a_hud.Line(_pivot, a_originPos, HUD_COL_CAMERA, 1.0f);
					}
					else
					{
						const Math::Vector3 _offsetPos =
							a_originPos + _offset;
						a_hud.Line(a_originPos, _offsetPos, HUD_COL_CAMERA, 1.0f);
						a_hud.Marker(_offsetPos, HUD_COL_CAMERA, "TPS Offset", 5.0f);
					}
				}
			}
		}
	}

	void SceneViewPanel::DrawEntityHUD(const ImVec2& a_pos, const ImVec2& a_rect, const ECS::Entity& a_entity, Engine::ECS::World* a_pWorld)
	{
		if (!a_pWorld) return;
		if (a_entity == ECS::Limits::INVALID_ENTITY) return;
		if (a_rect.x <= 0.0f || a_rect.y <= 0.0f) return;

		// 現在のカメラ行列を取得
		auto* _pGE = Engine::MainEngine::Instance().RefGraphicsEngine();
		if (!_pGE) return;
		const auto& _camData = _pGE->GetSceneView()->GetCPUCameraData();

		HudPainter _hud;
		_hud.viewProj = _camData.viewMat * _camData.projMat;
		_hud.origin = a_pos;
		_hud.size = a_rect;
		_hud.pDrawList = ImGui::GetWindowDrawList();
		if (!_hud.pDrawList) return;

		// 基準になるワールド行列
		const Math::Matrix _world = GetHudBaseMatrix(a_pWorld, a_entity);
		const Math::Vector3 _originPos = _world.Translation();

		//==================================================================================
		// 親子関係
		// 親の原点と線で結び、どこを基準にしたローカル座標なのかを一目で分かるようにする。
		//==================================================================================
		Math::Matrix _mParent = Math::Matrix::Identity();
		const bool _hasParent = TryGetParentWorldMatrix(a_pWorld, a_entity, _mParent);
		if (_hasParent)
		{
			const Math::Vector3 _parentPos = _mParent.Translation();
			_hud.Line(_parentPos, _originPos, HUD_COL_PARENT, 1.5f);
			_hud.Marker(_parentPos, HUD_COL_PARENT, "Parent", 4.0f);
		}

		DrawHudNodeOffset(_hud, a_pWorld, a_entity, _world, _originPos);
		DrawHudBooster(_hud, a_pWorld, a_entity, _world, _originPos);
		DrawHudFocusOffset(_hud, a_pWorld, a_entity, _originPos);
		DrawHudTPSOffset(_hud, a_pWorld, a_entity, _originPos);
	}
}
