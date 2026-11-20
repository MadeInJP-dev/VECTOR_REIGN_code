#include "GarageSequence.h"

#include "Engine/ECS/Schedule/SystemContext.h"	// ObjectContext が運ぶサービス群
#include "Engine/ECS/World/World.h"
#include "Engine/ECS/Components/GUIDComponent.h"
#include "Engine/GameObject/ObjectManager/ObjectManager.h"
#include "Engine/Input/InputManager/InputManager.h"
#include "Engine/Scene/SceneManager/SceneManager.h"
#include "Engine/MainEngine.h"
#include "Engine/Graphics/GraphicsEngine.h"
#include "Engine/Resource/Manager/ResourceManager/ResourceManager.h"
#include "Engine/Resource/Data/Texture/IO/TextureIO.h"
#include "Engine/EditorField/EditorField.h"

#include "Application/Object/ObjectPicker.h"
#include "Application/Object/UI/Core/UIBase.h"
#include "Application/Object/UI/Widget/UIButton/UIButton.h"
#include "Application/Object/Scene/PlayerSpawner/PlayerSpawner.h"
#include "Application/Object/Sequence/Menu/GarageSequence/Attachment/AttachmentPointList.h"
#include "Application/Object/Sequence/Menu/GarageSequence/Attachment/AttachmentPoint/AttachmentPoint.h"

#include "Application/Components/Transform/LocalTransformComponent.h"
#include "Application/Components/Transform/WorldMatrixComponent.h"
#include "Application/Components/Camera/ProjMatComponent.h"
#include "Application/Components/Camera/FocusParamComponent.h"
#include "Application/Components/Animation/AnimatorComponent.h"
#include "Engine/Graphics/Animation/AnimatorInstance/AnimatorInstance.h"
#include "Application/Components/Movement/LookAngleComponent.h"

//==========================================================================================
// GarageSequence
//
// ガレージのシーン全体にかかわるもの(カメラ・戻る・引き出し線・構え・BGM)を持つ進行役。
// 武器を選ぶ部分(子の AttachmentPointList)は、スポナーを渡して毎フレーム進める。
//
// ・機体は PlayerSpawner が出撃構成どおりに出す。付け替えもスポナー(ReplaceWeapon)に頼む。
// ・ボタンはシーンへ置いたものを GUID で引き、押されて何をするかをここが差し込む(HomeSequence と同じ)。
//   コールバックの中では ObjectContext を持てないので、押されたことだけ覚えて次の更新で処理する。
// ・カメラは GameObject の更新(ECS の後)で LocalTransform を書く。反映は次のフレームの行列計算。
//==========================================================================================
namespace App::Object
{
	namespace
	{
		/// <summary>
		/// 指数減衰の補間係数
		/// </summary>
		/// <param name="a_rate">係数(0 以下ならすぐに移る)</param>
		/// <param name="a_dt">経過時間(秒)</param>
		/// <returns>このフレームで寄せる割合(0〜1)</returns>
		float DampFactor(float a_rate, float a_dt)
		{
			if (!(a_rate > 0.0f) || !(a_dt > 0.0f)) return 1.0f;
			return 1.0f - std::exp(-a_rate * a_dt);
		}

		/// <summary>
		/// 板ポリ用の白テクスチャ(引き出し線)
		/// </summary>
		/// <param name="a_resourceManager">リソースマネージャー</param>
		/// <returns>白テクスチャ</returns>
		Engine::Handle<Engine::Resource::Texture> GetWhiteTexture(Engine::Resource::ResourceManager& a_resourceManager)
		{
			const auto _context = Engine::Resource::MakeManagerOnlyContext(&a_resourceManager, &a_resourceManager.RefAssetDatabase());
			return Engine::Resource::TextureIO::LoadTexture(Core::GUID(), Engine::TexColor::WHITE, &_context);
		}

		/// <summary>
		/// 矩形の中心から a_target へ向かう線が、矩形の縁と交わる点
		/// </summary>
		/// <param name="a_center">矩形の中心</param>
		/// <param name="a_halfSize">矩形の大きさの半分</param>
		/// <param name="a_target">線の先</param>
		/// <returns>縁と交わる点(矩形の中なら a_target)</returns>
		Math::Vector2 ClipToRectEdge(const Math::Vector2& a_center, const Math::Vector2& a_halfSize, const Math::Vector2& a_target)
		{
			const Math::Vector2 _d = a_target - a_center;
			const float _tx = (std::abs(_d.x) > 1e-4f) ? a_halfSize.x / std::abs(_d.x) : FLT_MAX;
			const float _ty = (std::abs(_d.y) > 1e-4f) ? a_halfSize.y / std::abs(_d.y) : FLT_MAX;
			const float _t = std::min({ _tx, _ty, 1.0f });
			return a_center + _d * _t;
		}
	}

	//======================================================================================
	// 更新
	//======================================================================================
	void GarageSequence::Update(Engine::GameObject::ObjectContext& a_context)
	{
		// カーソルの固定を切る(ホームと同じ。固定したままだと箱を押せない)
		if (m_isReleaseCursorLock && a_context.pServices && a_context.pServices->pInputManager)
		{
			if (a_context.pServices->pInputManager->IsCursorLockActive())
			{
				a_context.pServices->pInputManager->SetCursorCentered(false);
			}
		}

		TryBindButtons(a_context);

		auto* _pPointList = FindPointList();
		auto* _pSpawner = Picker::Find<PlayerSpawner>(a_context.pObjectManager, m_spawnerGUID);

		// 戻る : ボタンかキー(エディター操作中・文字入力中は受けない)
		bool _isBack = m_isBackRequested;
		m_isBackRequested = false;
		if (m_isBound && a_context.pServices && a_context.pServices->pInputManager)
		{
			const auto& _input = *a_context.pServices->pInputManager;
			if (_input.IsGameInputEnable() && _input.IsPress(m_backAction)) _isBack = true;
		}
		if (_isBack) OnBack(a_context, _pPointList);

		// 武器を選ぶ部分
		if (_pPointList) _pPointList->Tick(a_context, _pSpawner);

		UpdateCamera(a_context, _pPointList);
		UpdateStance(a_context, _pSpawner);

		m_bgm.Update(a_context);
	}

	Garage::AttachmentPointList* GarageSequence::FindPointList() const
	{
		if (!RefObjectManager()) return nullptr;

		for (const Engine::GameObject::ObjectHandle& _childHandle : GetChildHandles())
		{
			Engine::GameObject::BaseObject* _pChild = RefObjectManager()->RefObject(_childHandle);

			if (auto* _pList = Core::TypeInfo::Cast<Garage::AttachmentPointList>(_pChild)) return _pList;
		}
		return nullptr;
	}

	//======================================================================================
	// 戻るボタンへ差し込む
	//======================================================================================
	void GarageSequence::TryBindButtons(Engine::GameObject::ObjectContext& a_context)
	{
		if (m_isBound) return;

		auto* _pObjectManager = a_context.pObjectManager;
		if (!_pObjectManager) return;

		Picker::CheckFound<UIButton>(_pObjectManager, m_backButtonGUID, "GarageSequence", "BackButton");
		if (auto* _pBack = Picker::Find<UIButton>(_pObjectManager, m_backButtonGUID))
		{
			_pBack->SetOnClick([this]() { m_isBackRequested = true; });
		}

		m_isBound = true;
	}

	//======================================================================================
	// 戻る : 項目を選んでいれば全体へ、全体ならホームへ
	//======================================================================================
	void GarageSequence::OnBack(Engine::GameObject::ObjectContext& a_context, Garage::AttachmentPointList* a_pPointList)
	{
		if (a_pPointList && a_pPointList->IsZoom())
		{
			a_pPointList->ReserveSelect({});
			return;
		}

		if (m_isLeaving) return;
		if (!m_homeSceneGUID.IsValid())
		{
			ENGINE_WARNING("[GarageSequence] 戻る先(ホームのシーン)が設定されていません");
			return;
		}
		if (!a_context.pServices || !a_context.pServices->pSceneManager) return;

		m_isLeaving = true;
		a_context.pServices->pSceneManager->ReserveChangeScene(m_homeSceneGUID, Engine::Scene::ESceneChangeType::Replace);
	}

	//======================================================================================
	// 構え : 出した機体のアニメーターのパラメーター StanceWeight を書く
	//--------------------------------------------------------------------------------------
	// 構えの中身(どのボーンをどれだけ回すか)はアニメーター(PlayerBase の FixedPose)が持つ。
	// ここは効かせるか(1)・効かせないか(0)だけを毎フレーム書く。寄せる速さもアニメーター側。
	//======================================================================================
	void GarageSequence::UpdateStance(Engine::GameObject::ObjectContext& a_context, const PlayerSpawner* a_pSpawner)
	{
		if (!a_context.pWorld || !a_pSpawner) return;
		auto& _world = *a_context.pWorld;

		const Engine::ECS::Entity _player = a_pSpawner->GetPlayerEntity();
		if (_player == Engine::ECS::Limits::INVALID_ENTITY || !_world.IsAliveEntity(_player)) return;

		// 視線を機体の正面へ合わせる。
		// 入力で動かさない機体は視線(LookAngle)が 0 のまま残り、機体の向きとの差の分だけ
		// 加算ポーズ(AdditivePoseSystem)が上半身をねじってしまうため
		if (_world.HasComponent<Component::LookAngleComponent>(_player) && _world.HasComponent<Component::LocalTransformComponent>(_player))
		{
			const auto* _pTrans = _world.RefData<Component::LocalTransformComponent>(_player);
			auto* _pLook = _world.RefData<Component::LookAngleComponent>(_player);
			const Math::Vector3 _forward = _pTrans ? Math::Matrix::CreateFromQuaternion(_pTrans->quat).Forward() : Math::Vector3();
			if (_pLook && (_forward.x * _forward.x + _forward.z * _forward.z) > 1e-6f)
			{
				_pLook->Yaw = DirectX::XMConvertToDegrees(std::atan2(_forward.x, _forward.z));
				_pLook->Pitch = 0.0f;
			}
		}

		// 効かせるかをアニメーターのパラメーターへ書く(遷移には使わない連続値なので、毎フレーム書いてよい)
		static const UINT STANCE_WEIGHT_HASH = Core::String::ToHash("StanceWeight");
		const auto* _pAnimComp = _world.RefData<Component::AnimatorComponent>(_player);
		if (!_pAnimComp) return;

		auto& _instancePool = _world.RefResource<Engine::Pool::ItemPool<Engine::Graphics::Animation::AnimatorInstance>>();
		if (auto* _pInstance = _instancePool.Ref(_pAnimComp->instanceHandle))
		{
			_pInstance->RefParam().SetFloat(STANCE_WEIGHT_HASH, m_isStanceEnabled ? 1.0f : 0.0f);
		}
	}

	//======================================================================================
	// カメラ
	//--------------------------------------------------------------------------------------
	// 全体 : 読み込んだときの位置と向き(速さは m_cameraRate)
	// 寄り : 選んでいる項目の目標値(位置・向き・ピント・速さは項目ごと)
	//======================================================================================
	void GarageSequence::UpdateCamera(Engine::GameObject::ObjectContext& a_context, const Garage::AttachmentPointList* a_pPointList)
	{
		if (!a_context.pWorld) return;
		auto& _world = *a_context.pWorld;

		const Engine::ECS::Entity _camera = _world.GetEntity(m_cameraGUID);
		if (!_world.IsAliveEntity(_camera)) return;

		auto* _pTrans = _world.RefData<Component::LocalTransformComponent>(_camera);
		if (!_pTrans) return;
		auto* _pFocus = _world.HasComponent<Component::FocusParamComponent>(_camera)
			? _world.RefData<Component::FocusParamComponent>(_camera) : nullptr;

		// 全体の構図は読み込んだときの位置と向き
		if (!m_isCameraCaptured)
		{
			m_overviewCamPos = _pTrans->pos;
			m_overviewCamQuat = _pTrans->quat;
			m_overviewFocus = _pFocus ? _pFocus->focusDistance : 10.0f;
			m_camPos = m_overviewCamPos;
			m_camQuat = m_overviewCamQuat;
			m_camFocus = m_overviewFocus;
			m_isCameraCaptured = true;
		}

		Math::Vector3 _goalPos = m_overviewCamPos;
		Math::Quaternion _goalQuat = m_overviewCamQuat;
		float _goalFocus = m_overviewFocus;
		float _rate = m_cameraRate;

		if (const Garage::AttachmentPoint* _pPoint = a_pPointList ? a_pPointList->GetSelectedPoint() : nullptr)
		{
			const Garage::CameraState& _state = _pPoint->GetCameraState();
			_goalPos = _state.pos;
			_goalQuat = _state.rot;
			_goalQuat.Normalize();
			_goalFocus = _state.focusDistance;
			_rate = _state.rate;
		}

		const float _t = DampFactor(_rate, a_context.dt);
		m_camPos = m_camPos + (_goalPos - m_camPos) * _t;
		m_camQuat = Math::Quaternion::Slerp(m_camQuat, _goalQuat, _t);
		m_camFocus = m_camFocus + (_goalFocus - m_camFocus) * _t;

		_pTrans->pos = m_camPos;
		_pTrans->quat = m_camQuat;
		_pTrans->isDirty = true;
		if (_pFocus) _pFocus->focusDistance = m_camFocus;
	}

	bool GarageSequence::TryGetMountPos(Engine::GameObject::ObjectContext& a_context, const PlayerSpawner& a_spawner, Component::EWeaponMount a_mount, Math::Vector3& a_outPos) const
	{
		if (!a_context.pWorld) return false;
		auto& _world = *a_context.pWorld;

		// 武器が付いていれば武器の位置、無ければ取り付け口の位置
		Engine::ECS::Entity _entity = a_spawner.GetWeaponEntity(a_mount);
		if (_entity == Engine::ECS::Limits::INVALID_ENTITY || !_world.IsAliveEntity(_entity))
		{
			_entity = a_spawner.GetMountEntity(a_mount);
		}
		if (_entity == Engine::ECS::Limits::INVALID_ENTITY || !_world.IsAliveEntity(_entity)) return false;

		const auto* _pWorldMat = _world.RefData<Component::WorldMatrixComponent>(_entity);
		if (!_pWorldMat) return false;

		a_outPos = Math::Matrix(_pWorldMat->worldMat).Translation();
		return true;
	}

	bool GarageSequence::WorldToScreen(Engine::GameObject::ObjectContext& a_context, const Math::Vector3& a_world, Math::Vector2& a_outScreen) const
	{
		if (!a_context.pWorld || !a_context.pServices || !a_context.pServices->pMainEngine) return false;
		auto& _world = *a_context.pWorld;

		const Engine::ECS::Entity _camera = _world.GetEntity(m_cameraGUID);
		if (!_world.IsAliveEntity(_camera)) return false;

		const auto* _pProj = _world.RefData<Component::ProjMatComponent>(_camera);
		const auto* _pWorldMat = _world.RefData<Component::WorldMatrixComponent>(_camera);
		if (!_pProj || !_pWorldMat) return false;

		// HUD の SubmitUI が座標を解釈する基準(MissileSalvoSystem と同じ)
		const auto* _pGraphicsEngine = a_context.pServices->pMainEngine->RefGraphicsEngine();
		const float _w = static_cast<float>(_pGraphicsEngine->GetRenderWidth());
		const float _h = static_cast<float>(_pGraphicsEngine->GetRenderHeight());

		const Math::Matrix _viewProj = Math::Matrix(_pWorldMat->worldMat).Invert() * Math::Matrix(_pProj->projMat);
		const Math::Vector4 _clip = Math::Vector4::Transform(a_world, _viewProj);
		if (_clip.w <= 1e-4f) return false;

		const float _invW = 1.0f / _clip.w;
		a_outScreen = { (_clip.x * _invW * 0.5f + 0.5f) * _w, (0.5f - _clip.y * _invW * 0.5f) * _h };
		return true;
	}

	//======================================================================================
	// 描画 : 引き出し線(全体のときだけ)
	//--------------------------------------------------------------------------------------
	// 取り付け口の位置(画面)から、項目の箱の縁までを1本の細い板で結ぶ。根元には小さな菱形を置く
	//======================================================================================
	void GarageSequence::Draw(Engine::GameObject::ObjectContext& a_context)
	{
		const auto* _pPointList = FindPointList();
		if (!_pPointList || _pPointList->IsZoom()) return;
		if (!a_context.pServices || !a_context.pServices->pMainEngine || !a_context.pServices->pResourceManager) return;

		const auto* _pSpawner = Picker::Find<PlayerSpawner>(a_context.pObjectManager, m_spawnerGUID);
		if (!_pSpawner) return;

		auto* _pGE = a_context.pServices->pMainEngine->RefGraphicsEngine();
		if (!_pGE) return;

		const auto _white = GetWhiteTexture(*a_context.pServices->pResourceManager);

		for (const Garage::AttachmentPoint* _pPoint : _pPointList->GetPoints())
		{
			const auto* _pBox = Picker::Find<UIBase>(a_context.pObjectManager, _pPoint->GetBoxButtonGUID());
			if (!_pBox || !_pBox->IsVisibleInHierarchy(a_context)) continue;

			Math::Vector3 _mountPos = {};
			if (!TryGetMountPos(a_context, *_pSpawner, _pPoint->GetMount(), _mountPos)) continue;

			Math::Vector2 _point = {};
			if (!WorldToScreen(a_context, _mountPos, _point)) continue;

			const UIAnchor _anchor = _pBox->CalcWorldAnchor();	// 画面での置き場所(親の行列込み)
			const Math::Vector2 _edge = ClipToRectEdge(_anchor.pixelPos, _anchor.pixelSize * 0.5f * _anchor.scale, _point);

			const Math::Vector2 _d = _edge - _point;
			const float _length = _d.Length();
			if (_length < 1.0f) continue;

			Engine::Graphics::SpriteSubmitDesc _line = {};
			_line.texHandle = _white;
			_line.pixelPos = (_edge + _point) * 0.5f;
			_line.pixelSize = { _length, m_lineWidth };
			_line.rotationDeg = DirectX::XMConvertToDegrees(std::atan2(_d.y, _d.x));
			_line.color = m_lineColor;
			_line.Zlayer = _anchor.layer - 0.5f;	// 箱の下へ
			_pGE->RefDrawSubmitter()->SubmitUI(_line);

			Engine::Graphics::SpriteSubmitDesc _dot = _line;
			_dot.pixelPos = _point;
			_dot.pixelSize = { 10.0f, 10.0f };
			_dot.rotationDeg = 45.0f;
			_pGE->RefDrawSubmitter()->SubmitUI(_dot);
		}
	}

	//======================================================================================
	// 解放 : カーソルの固定を設定値へ戻す
	//======================================================================================
	void GarageSequence::Release(Engine::GameObject::ObjectContext& a_context)
	{
		m_bgm.Release(a_context);

		if (!m_isReleaseCursorLock) return;
		if (!a_context.pServices) return;
		if (!a_context.pServices->pInputManager) return;

		const bool _isLocked = a_context.pServices->pInputManager->GetConfig().isCursorLockedToCenter;
		a_context.pServices->pInputManager->SetCursorCentered(_isLocked);
	}

	//======================================================================================
	// シリアライズ
	//======================================================================================
	void GarageSequence::Archive(Engine::Persistence::Archive& a_ar, Engine::GameObject::ObjectContext& /*a_context*/)
	{
		a_ar.GUIDField("SpawnerGUID", m_spawnerGUID);
		a_ar.GUIDField("CameraGUID", m_cameraGUID);
		a_ar.GUIDField("HomeSceneGUID", m_homeSceneGUID);
		a_ar.GUIDField("BackButtonGUID", m_backButtonGUID);
		Game::ActionField(a_ar, "BackActionName", m_backAction);

		a_ar.Field("CameraRate", m_cameraRate);
		a_ar.Field("IsStanceEnabled", m_isStanceEnabled);
		a_ar.Field("LineWidth", m_lineWidth);
		a_ar.Field("LineColor", m_lineColor);
		a_ar.Field("IsReleaseCursorLock", m_isReleaseCursorLock);

		m_bgm.Archive(a_ar);

		if (a_ar.IsLoading())
		{
			// 指し先が変わったので差し込み直す
			m_isBound = false;
			m_isBackRequested = false;
		}
	}

	//======================================================================================
	// インスペクター
	//======================================================================================
	void GarageSequence::DrawInspector(Engine::GameObject::ObjectContext& a_context)
	{
		auto* _pObjectManager = a_context.pObjectManager;
		if (!a_context.pServices || !a_context.pWorld) return;
		auto& _world = *a_context.pWorld;

		Engine::EditorField::Header("Attachment");
		if (auto* _pPointList = FindPointList())
		{
			Engine::EditorField::Value("PointList", "%s", Picker::MakeLabel(_pPointList).c_str());
			Engine::EditorField::HelpText("取り付け口ごとの項目・一覧・性能の板は AttachmentPointList とその子で設定する");
		}
		else
		{
			Engine::EditorField::WarningText("AttachmentPointList を子に置くこと");
		}

		Engine::EditorField::Header("Scene");
		Picker::DrawCombo<PlayerSpawner>("Spawner", _pObjectManager, m_spawnerGUID);
		Engine::EditorField::Tooltip("機体を出す PlayerSpawner。Controllable は切っておくこと");

		Engine::ECS::Entity _camera = _world.GetEntity(m_cameraGUID);
		if (Engine::EditorField::Field("Camera Entity", _camera))
		{
			if (_world.IsAliveEntity(_camera) && _world.HasComponent<Engine::ECS::GUIDComponent>(_camera))
			{
				m_cameraGUID = _world.RefData<Engine::ECS::GUIDComponent>(_camera)->guid;
				m_isCameraCaptured = false;
			}
		}
		Engine::EditorField::Text("%s", m_cameraGUID.String().c_str());
		Engine::EditorField::AssetField(*a_context.pServices, "HomeScene", Engine::Resource::EAssetType::Scene, m_homeSceneGUID);

		Engine::EditorField::Header("Back");
		if (Picker::DrawCombo<UIButton>("BackButton", _pObjectManager, m_backButtonGUID)) m_isBound = false;
		Engine::EditorField::Field("BackAction", m_backAction);
		Engine::EditorField::Tooltip("押すと Back ボタンと同じく、寄りなら全体へ・全体ならホームへ戻る");

		Engine::EditorField::Header("Camera");
		Engine::EditorField::Field("OverviewRate", m_cameraRate, 0.1f, 0.0f, 60.0f);
		Engine::EditorField::Tooltip("全体の構図へ戻る速さ。寄るときの構図と速さは AttachmentPoint ごと");
		if (Engine::EditorField::Button("Recapture Overview")) m_isCameraCaptured = false;
		Engine::EditorField::Tooltip("今のカメラの位置と向きを、全体の構図として覚え直す");

		Engine::EditorField::Header("Stance");
		Engine::EditorField::Field("Enabled", m_isStanceEnabled);
		Engine::EditorField::Tooltip("機体に構え(仁王立ちで銃を構える)を効かせるか。アニメーターのパラメーター StanceWeight を 1 / 0 にする");
		Engine::EditorField::HelpText("構えの角度はアニメーター(PlayerBase の Pose Modifiers の FixedPose)で直す");

		Engine::EditorField::Header("Line");
		Engine::EditorField::Field("LineWidth", m_lineWidth, 0.1f, 0.5f, 20.0f);
		Engine::EditorField::Field("LineColor", m_lineColor);

		Engine::EditorField::Header("Behavior");
		Engine::EditorField::Field("ReleaseCursorLock", m_isReleaseCursorLock);
		m_bgm.DrawInspector(a_context);
	}
}
