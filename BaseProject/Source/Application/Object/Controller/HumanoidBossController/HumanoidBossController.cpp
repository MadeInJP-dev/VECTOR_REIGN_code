#include "HumanoidBossController.h"

// エンジン
#include "Engine/ECS/System/SystemContext.h"
#include "Engine/Resource/Manager/ResourceManager/ResourceManager.h"
#include "Engine/Resource/Data/Prefab/Prefab.h"
#include "Engine/EditorField/EditorField.h"	// コンポーネントの Traits が使うので先に置く

// App
#include "Application/ECS/World/APPWorld.h"
#include "Application/Utility/PrefabSpawnHelper.h"

#include "Application/Components/Input/ControllerDrivenTag.h"
#include "Application/Components/Combat/TargetEntityComponent.h"
#include "Application/Components/Combat/HealthComponent.h"
#include "Application/Components/Combat/ActionIntentComponent.h"
#include "Application/Components/Combat/AimResultComponent.h"
#include "Application/Components/Combat/AimPointComponent.h"
#include "Application/Components/Movement/LookAngleComponent.h"
#include "Application/Components/Movement/MoveIntentComponent.h"
#include "Application/Components/Movement/BoostIntentComponent.h"
#include "Application/Components/Movement/BoostParamsComponent.h"
#include "Application/Components/Movement/BoostStateComponent.h"
#include "Application/Components/Movement/ActualVelocityComponent.h"
#include "Application/Components/Movement/DesiredVelocityComponent.h"
#include "Application/Components/Physics/GroundStateComponent.h"
#include "Application/Components/Transform/LocalTransformComponent.h"
#include "Application/Components/Transform/WorldMatrixComponent.h"
#include "Application/Components/Attachment/AttachmentSlotsComponent.h"
#include "Application/Components/Weapon/Hand/WeaponStateComponent.h"
#include "Application/Components/Weapon/Shoulder/MissileLockComponent.h"
#include "Application/Components/Weapon/Shoulder/MissileFireComponent.h"

namespace App::Object
{
	namespace
	{
		// 持っていれば中身を、持っていなければ nullptr を返す
		template<typename T>
		T* FindComponent(Engine::ECS::World& a_world, Engine::ECS::Entity a_entity)
		{
			if (a_entity == Engine::ECS::Limits::INVALID_ENTITY) return nullptr;
			if (!a_world.HasComponent<T>(a_entity)) return nullptr;
			return a_world.RefData<T>(a_entity);
		}
	}

	void HumanoidBossController::Awake(Engine::GameObject::ObjectContext& a_context)
	{
		// シーケンスのウェーブに載っていれば、呼ばれる(Appear)まで出さない
		if (m_isHoldAppear) return;

		Spawn(a_context);
	}

	//======================================================================================
	// 更新 : 材料を集める → 考える → ボスの入力へ書く
	//--------------------------------------------------------------------------------------
	// オブジェクトの更新は ECS の PostUpdate の後に回るので、相手の位置は今フレームの最終値。
	// 書いた入力は次のフレームの PreUpdate 以降でシステムが読む(プレイヤーの入力と同じ流れ)
	//======================================================================================
	void HumanoidBossController::Update(Engine::GameObject::ObjectContext& a_context)
	{
		if (!m_isSpawned || !m_isEntityAlive || !a_context.pWorld) return;

		auto& _world = *a_context.pWorld;

		// 体力が尽きて消えたら、ウェーブの生存数から外れる
		if (!_world.IsAliveEntity(m_entity))
		{
			m_isEntityAlive = false;
			m_entity = Engine::ECS::Limits::INVALID_ENTITY;
			return;
		}

		// 死んでいる間は何も頼まない。入力は一度だけ止めておく
		// (消えるまでの間は DeathStateSystem も入力を握りつぶしている)
		if (Component::IsDeadEntity(_world, m_entity))
		{
			if (!m_isDeadStopped)
			{
				m_brain.Stop();
				StopInput(a_context);
				m_isDeadStopped = true;
			}
			return;
		}

		// 戦闘開始 : 出てから待ち時間が過ぎたら(一度だけ。エディターの Stop で止めたら止まったまま)
		m_appearTime += a_context.dt;
		if (!m_isAutoStarted && m_isStartCombatOnAppear && m_appearTime >= m_combatStartDelay)
		{
			m_isCombatStarted = true;
			m_isAutoStarted   = true;
		}

		const HumanoidBossSense _sense = GatherSense(a_context);
		const HumanoidBossOrder _order = m_brain.Think(_sense, m_isCombatStarted, a_context.dt);

		ApplyOrder(a_context, _order);

		if (_order.isMissileRequest) RequestMissileSalvo(a_context);
	}

	//======================================================================================
	// 生成
	//--------------------------------------------------------------------------------------
	// 即時生成でエンティティIDを握る(遅延生成だとIDが返らず、入力を書く相手が分からない)。
	// オブジェクトの Awake / Update は ECS の反復の外なので、その場で作ってよい
	//======================================================================================
	bool HumanoidBossController::Spawn(Engine::GameObject::ObjectContext& a_context)
	{
		if (m_isSpawned) return true;
		if (!a_context.pWorld || !a_context.pServices || !a_context.pServices->pResourceManager) return false;

		auto& _world = *a_context.pWorld;
		auto& _rm    = *a_context.pServices->pResourceManager;

		// 置いた直後(プレハブ未設定)もここを通るので、止めずに警告だけ出す
		if (!m_prefabGUID.IsValid())
		{
			ENGINE_WARNING("HumanoidBossController : ボスのプレハブが設定されていません");
			return false;
		}

		// 生成に使うので実体ができるまで待つ
		m_prefabRef = _rm.LoadImmediate<Engine::Resource::Prefab>(m_prefabGUID);

		const auto* _pPrefab = _rm.Get(m_prefabRef);
		if (!_pPrefab || _pPrefab->GetSignature().none())
		{
			// 空のまま実体化すると、コンポーネントを持たないエンティティが出る
			ENGINE_WARNING("HumanoidBossController : プレハブを読めませんでした : %s", m_prefabGUID.String().c_str());
			return false;
		}

		App::Utility::SpawnParams _params = {};
		_params.pos  = m_spawnPos;
		_params.quat = Math::Quaternion::CreateFromYawPitchRoll(DirectX::XMConvertToRadians(m_spawnYaw), 0.0f, 0.0f);
		_params.isOverrideRotation = true;

		std::vector<Engine::Resource::PrefabInstanceData> _instanceVec = {};
		if (!App::Utility::BuildSpawnInstanceData(_world, *_pPrefab, _params, _instanceVec))
		{
			ENGINE_WARNING("HumanoidBossController : プレハブから生成の材料を作れませんでした");
			return false;
		}

		// 入力はこのクラスが作る印(敵の自動射撃・プレイヤーの溜め撃ちから外す)
		App::Utility::EnsureInstanceComponent(_world, _instanceVec[0], _world.GetCompTypeID<Component::ControllerDrivenTag>());

		// 視点角も体の向きへそろえる(視点角へ寄せる旋回が、最初の数フレームで向きを戻してしまうため)
		if (uint8_t* _pLookBuf = App::Utility::EnsureInstanceComponent(_world, _instanceVec[0], _world.GetCompTypeID<Component::LookAngleComponent>()))
		{
			// バイト列の置き場はアライメントが揃っていないので、手元へ写してから触る
			Component::LookAngleComponent _look = {};
			std::memcpy(&_look, _pLookBuf, sizeof(_look));
			_look.Yaw = m_spawnYaw;
			std::memcpy(_pLookBuf, &_look, sizeof(_look));
		}

		m_entity = App::Utility::CreateInstanceNow(_world, _instanceVec);
		if (m_entity == Engine::ECS::Limits::INVALID_ENTITY)
		{
			ENGINE_WARNING("HumanoidBossController : ボスのエンティティを作れませんでした");
			return false;
		}

		m_isSpawned       = true;
		m_isEntityAlive   = true;
		m_isCombatStarted = false;
		m_isAutoStarted   = false;
		m_isDeadStopped   = false;
		m_appearTime      = 0.0f;
		m_brain.Reset();
		return true;
	}

	//======================================================================================
	// 判断の材料
	//======================================================================================
	HumanoidBossSense HumanoidBossController::GatherSense(Engine::GameObject::ObjectContext& a_context) const
	{
		auto& _world = *a_context.pWorld;

		HumanoidBossSense _sense = {};

		if (const auto* _pTrs = FindComponent<Component::LocalTransformComponent>(_world, m_entity))
		{
			_sense.selfPos = _pTrs->pos;
		}
		if (const auto* _pLook = FindComponent<Component::LookAngleComponent>(_world, m_entity))
		{
			_sense.lookYaw      = _pLook->Yaw;
			_sense.lookPitch    = _pLook->Pitch;
			_sense.lookMaxPitch = _pLook->maxPitch;
		}
		if (const auto* _pBoostParams = FindComponent<Component::BoostParamsComponent>(_world, m_entity))
		{
			_sense.boostFuelPerUse = _pBoostParams->boostFuel;
		}
		if (const auto* _pBoostState = FindComponent<Component::BoostStateComponent>(_world, m_entity))
		{
			_sense.boostFuel = _pBoostState->currentFuel;
		}
		// 足元のレイを持たないボスもあり得るので、持っているときだけ見る
		if (const auto* _pGround = FindComponent<Component::GroundStateComponent>(_world, m_entity))
		{
			_sense.isGrounded = _pGround->isGround;
		}

		//----------------------------------------------------------
		// 弾速 : 左手の武器(無ければ右手)から。武器ごとに変わるため
		//----------------------------------------------------------
		if (const auto* _pSlots = FindComponent<Component::AttachmentSlotsComponent>(_world, m_entity))
		{
			for (const Engine::ECS::Entity _weapon : { _pSlots->leftWeapon.id, _pSlots->rightWeapon.id })
			{
				const auto* _pWeapon = FindComponent<Component::WeaponStateComponent>(_world, _weapon);
				if (!_pWeapon || _pWeapon->bulletSpeed <= 0.0f) continue;

				_sense.bulletSpeed = _pWeapon->bulletSpeed;
				break;
			}
		}

		//----------------------------------------------------------
		// 相手 : 索敵(SearchPlayerSystem)が書いた相手の位置と実速度
		//----------------------------------------------------------
		const auto* _pTarget = FindComponent<Component::TargetEntityComponent>(_world, m_entity);
		if (!_pTarget) return _sense;

		const Engine::ECS::Entity _targetEntity = _pTarget->targetEntity;
		_sense.targetDistance = _pTarget->distance;

		const auto* _pTargetWorld = FindComponent<Component::WorldMatrixComponent>(_world, _targetEntity);
		if (!_pTargetWorld) return _sense;

		_sense.hasTarget = true;
		_sense.targetPos = Math::Matrix(_pTargetWorld->worldMat).Translation();

		// 偏差撃ち用。加減速を通した実速度を優先し、持っていなければ目標速度で代用する
		if (const auto* _pActual = FindComponent<Component::ActualVelocityComponent>(_world, _targetEntity))
		{
			_sense.targetVel = _pActual->value;
		}
		else if (const auto* _pDesired = FindComponent<Component::DesiredVelocityComponent>(_world, _targetEntity))
		{
			_sense.targetVel = _pDesired->value;
		}

		return _sense;
	}

	//======================================================================================
	// 判断の結果をボスの入力へ書く(プレイヤーの InputMoveSystem / InputActionSystem に相当)
	//======================================================================================
	void HumanoidBossController::ApplyOrder(Engine::GameObject::ObjectContext& a_context, const HumanoidBossOrder& a_order)
	{
		auto& _world = *a_context.pWorld;

		// 視点角 → 機体の向き(RotationSystem)・上体の狙い(AdditivePoseSystem)・ブーストの向き
		if (auto* _pLook = FindComponent<Component::LookAngleComponent>(_world, m_entity))
		{
			_pLook->Yaw   = a_order.lookYaw;
			_pLook->Pitch = a_order.lookPitch;
		}

		// 視点基準の移動入力 → CharacterMovementSystem
		if (auto* _pMove = FindComponent<Component::MoveIntentComponent>(_world, m_entity))
		{
			_pMove->value = a_order.move;
		}

		// ブースト入力 → RobotBoostSystem
		if (auto* _pBoost = FindComponent<Component::BoostIntentComponent>(_world, m_entity))
		{
			_pBoost->isBoostIntent = a_order.isBoost;
			_pBoost->isBoostTriger = a_order.isBoostTrigger;
		}

		// 発射入力 → AttachmentDispatchSystem が手の武器へ配る。
		// ミサイルは溜め撃ちではなく一斉射を頼むので、溜めの入力は使わない
		if (auto* _pAction = FindComponent<Component::ActionIntentComponent>(_world, m_entity))
		{
			_pAction->isLeftWeaponShoot  = a_order.isShoot;
			_pAction->isRightWeaponShoot = a_order.isShoot;
			_pAction->isMissileHold      = false;
			_pAction->isLeftMissileHold  = false;
		}

		// 狙点(カメラのレイの代わり) → 武器はこの点へ向けて撃つ
		if (auto* _pAim = FindComponent<Component::AimResultComponent>(_world, m_entity))
		{
			_pAim->pos       = a_order.aimPos;
			_pAim->dir       = a_order.aimDir;
			_pAim->hitEntity = Engine::ECS::Limits::INVALID_ENTITY;
			_pAim->isHit     = false;
			_pAim->isValid   = a_order.isAimValid;
		}
	}

	//======================================================================================
	// ミサイルの一斉射を頼む
	//--------------------------------------------------------------------------------------
	// プレイヤー(MissileSalvoSystem)との違いは溜め方だけ。狙う相手は最初から1体に決まっているので
	// 溜めが要らず、全弾をその1体へ割り振る。撃ち出しは肩の武器の側(MissileFireSystem)で同じ。
	// 狙う点は相手の AimPointComponent(無ければ原点)で、MissileLockComponent の targetOffsetY は
	// そこからさらに上へずらす量。
	//======================================================================================
	void HumanoidBossController::RequestMissileSalvo(Engine::GameObject::ObjectContext& a_context)
	{
		auto& _world = *a_context.pWorld;

		const auto* _pTarget   = FindComponent<Component::TargetEntityComponent>(_world, m_entity);
		const auto* _pSlots    = FindComponent<Component::AttachmentSlotsComponent>(_world, m_entity);
		const auto* _pMissile  = FindComponent<Component::MissileLockComponent>(_world, m_entity);
		const auto* _pSelfMat  = FindComponent<Component::WorldMatrixComponent>(_world, m_entity);
		if (!_pTarget || !_pSlots || !_pMissile || !_pSelfMat) return;

		const Engine::ECS::Entity _targetEntity = _pTarget->targetEntity;
		const auto* _pTargetMat = FindComponent<Component::WorldMatrixComponent>(_world, _targetEntity);
		if (!_pTargetMat) return;

		const Engine::ECS::Entity _pod = _pSlots->missile.id;
		if (_pod == Engine::ECS::Limits::INVALID_ENTITY || !_world.IsAliveEntity(_pod)) return;

		// 発射中・待ち時間中なら頼まずに捨てる。溜めておくと、明けた瞬間に立て続けに撃ってしまう
		auto* _pPodFire = FindComponent<Component::MissileFireComponent>(_world, _pod);
		if (!_pPodFire || !_pPodFire->IsReady()) return;

		Math::Vector3 _targetPos = Component::GetAimPointPos(_world, _targetEntity, Math::Matrix(_pTargetMat->worldMat));
		_targetPos.y += _pMissile->targetOffsetY;

		const Math::Matrix& _selfMat = _pSelfMat->worldMat;
		const Math::Vector3 _selfPos = { _selfMat._41, _selfMat._42, _selfMat._43 };

		// 相手は1体なので全弾が同じ的を追う。散らし角のぶんだけ
		// いったん広がってから、HomingSystem が寄せてくる
		auto& _req = _pPodFire->request;
		_req.targets[0]    = _targetEntity;
		_req.targetCount   = 1;
		_req.targetOffsetY = _pMissile->targetOffsetY;
		_req.aimDir        = _targetPos - _selfPos;
		_req.isRequested   = true;
	}

	void HumanoidBossController::StopInput(Engine::GameObject::ObjectContext& a_context)
	{
		HumanoidBossOrder _stop = {};
		if (const auto* _pLook = FindComponent<Component::LookAngleComponent>(*a_context.pWorld, m_entity))
		{
			_stop.lookYaw   = _pLook->Yaw;
			_stop.lookPitch = _pLook->Pitch;
		}
		ApplyOrder(a_context, _stop);
	}

	//======================================================================================
	// 保存
	//======================================================================================
	void HumanoidBossController::Archive(Engine::Persistence::Archive& a_ar, Engine::GameObject::ObjectContext& /*a_context*/)
	{
		a_ar.GUIDField("PrefabGUID", m_prefabGUID);
		a_ar.Field("SpawnPos", m_spawnPos);
		a_ar.Field("SpawnYaw", m_spawnYaw);
		a_ar.Field("CombatStartDelay", m_combatStartDelay);
		a_ar.Field("IsStartCombatOnAppear", m_isStartCombatOnAppear);

		// 調整値(キーは以前の BossParamsComponent と同じ)
		m_brain.Archive(a_ar);
	}

	//======================================================================================
	// エディター
	//======================================================================================
	void HumanoidBossController::DrawInspector(Engine::GameObject::ObjectContext& a_context)
	{
		if (!a_context.pServices) return;
		auto& _services = *a_context.pServices;

		Engine::EditorField::Header("出現");
		Engine::EditorField::AssetField(_services, "ボスのプレハブ", Engine::Resource::EAssetType::Prefab, m_prefabGUID);
		Engine::EditorField::Field("生成位置", m_spawnPos, 0.1f);
		Engine::EditorField::Field("向き(度)", m_spawnYaw, 1.0f, -180.0f, 180.0f);
		Engine::EditorField::HelpText("SceneSequence のウェーブに載せると、そのウェーブが来るまで出ない");

		Engine::EditorField::Header("戦闘開始");
		Engine::EditorField::Field("出たら戦い始める", m_isStartCombatOnAppear);
		Engine::EditorField::Field("戦い始めるまで(秒)", m_combatStartDelay, 0.1f, 0.0f);
		Engine::EditorField::Tooltip("出てからこの秒数はその場で待つ(登場の演出を挟みたいとき)");

		// 動きを確かめたいとき用に、エディターからも始め/止めできるようにしておく
		if (m_isSpawned)
		{
			Engine::EditorField::Value("戦闘中", "%s", m_isCombatStarted ? "yes" : "no");
			if (Engine::EditorField::SmallButton(m_isCombatStarted ? "Stop" : "Start"))
			{
				m_isCombatStarted = !m_isCombatStarted;
			}
		}

		m_brain.DrawInspector();
	}
}
