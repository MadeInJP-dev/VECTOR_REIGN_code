#include "SwarmBossController.h"

// エンジン
#include "Engine/ECS/Schedule/SystemContext.h"
#include "Engine/Resource/Manager/ResourceManager/ResourceManager.h"
#include "Engine/Resource/Data/Prefab/Prefab.h"
#include "Engine/Resource/Data/EffectAsset/EffectAsset.h"
#include "Engine/Resource/Data/EffectPrefab/EffectPrefab.h"
#include "Engine/EditorField/EditorField.h"	// コンポーネントの Traits が使うので先に置く
#include "Engine/Audio/AudioManager.h"
#include "Engine/MainEngine.h"
#include "Engine/Graphics/GraphicsEngine.h"
#include "Engine/Graphics/Frame/SceneView/SceneView.h"
#include "Engine/Graphics/LightManager/LightManager.h"
#include "Engine/Graphics/Raytracing/RayEngine.h"
#include "Engine/Scene/SceneManager/SceneManager.h"

// App
#include "Engine/ECS/World/World.h"
#include "Application/Utility/PrefabSpawnHelper.h"
#include "Application/Utility/EffectPrefabSpawnHelper.h"
#include "Application/Utility/EffectSpawnHelper.h"

#include "Application/Components/Transform/LocalTransformComponent.h"
#include "Application/Components/Movement/MovementParamsComponent.h"
#include "Application/Components/Movement/DesiredVelocityComponent.h"
#include "Engine/ECS/Components/GUIDComponent.h"
#include "Application/Components/Entity/SpawnerComponent.h"
#include "Application/Components/Boid/SwarmBossBoidTag.h"
#include "Application/Components/Physics/ColliderComponent.h"
#include "Application/Components/Physics/SphereColliderComponent.h"
#include "Application/Components/Combat/HealthComponent.h"
#include "Application/Components/Boid/BoidContactDamageComponent.h"
#include "Application/Components/Physics/CapsuleColliderComponent.h"
#include "Application/Components/Input/PlayerControlTag.h"
#include "Application/WorldResource/SwarmContactDamageResource.h"
#include "Engine/ECS/Components/CollisionEvent.h"
#include "Application/Components/Boid/BoidSteeringParamsComponent.h"
#include "Application/Components/Boid/BoidWaveStateComponent.h"
#include "Application/Components/Render/EmissiveOverrideComponent.h"
#include "Application/Components/Render/ModelComponent.h"
#include "Application/Components/Render/RayTag.h"
#include "Application/Components/Transform/WorldMatrixComponent.h"
#include "Application/Components/Movement/LookAngleComponent.h"
#include "Application/Components/Movement/MoveIntentComponent.h"
#include "Application/Components/Boid/BoidLeaderComponent.h"
#include "Application/Components/Boid/PlatoonLeaderComponent.h"
#include "Application/Components/Boid/PlatoonSpinComponent.h"
#include "Application/Components/Boid/PlatoonFormationComponent.h"
#include "Application/Components/Boid/BoidSpawnerComponent.h"
#include "Application/Components/Boid/SearchGroundComponent.h"
#include "Application/WorldResource/WormWaveResource.h"
#include "Application/WorldResource/WormGroundEffectResource.h"
#include "Application/Components/Boid/WarmGroundEffectComponent.h"
#include "Application/Components/Boid/SwarmMissileComponent.h"
#include "Application/Components/Boid/BoidMembershipComponent.h"
#include "Application/Components/Camera/FollowTargetComponent.h"
#include "Application/Components/Combat/DefenseRatioComponent.h"
#include "Application/Components/Combat/AimPointComponent.h"
#include "Application/Components/Boid/SwarmBurstComponent.h"
#include "Application/Components/Movement/ActualVelocityComponent.h"
#include "Application/WorldResource/RadialBlurShakeResource.h"
#include "Application/Components/Effect/EffectAssetComponent.h"
#include "Application/Object/Sequence/Core/SequenceBgm.h"
#include "Application/WorldResource/DebugCommandResource.h"
#include "Application/Game/DebugKeys/DebugCommands.h"
#include "Application/Object/Controller/SwarmBossController/SwarmBossControllerShared.h"

namespace App::Object
{
	using namespace SwarmBossShared;

	namespace
	{
	// デバッグキーで体力を減らすときに、死亡の体力(m_deathHp)より多く残しておく数。
		// 数発撃てば死亡の行動へ入る程度
		constexpr uint32_t DEBUG_LOW_HEALTH_MARGIN = 50;

		//----------------------------------------------------------------------
		// 面の表 a_normal に垂直な2本(面の中の軸)。上向きを基準に作るので、
		// 面が真上・真下を向くとき以外は表が回っても軸が急に裏返らない
		//----------------------------------------------------------------------
		void MakePlaneBasis(const Math::Vector3& a_normal, Math::Vector3& a_outU, Math::Vector3& a_outV)
		{
			const Math::Vector3 _ref = (std::fabs(a_normal.y) < 0.999f) ? Math::Vector3::Up() : Math::Vector3::Right();
			a_outU = _ref.Cross(a_normal);
			a_outU.Normalize();
			a_outV = a_normal.Cross(a_outU);
		}
	}

	void SwarmBossController::PostDeserialize(Engine::GameObject::ObjectContext& /*a_context*/)
	{}
	void SwarmBossController::Awake(Engine::GameObject::ObjectContext& a_context)
	{
		// シーケンスのウェーブに載っていれば、呼ばれる(Appear)まで出さない
		if (m_isHoldAppear) return;

		// リーダー → 小隊長 → ボイドの順に生成
		Spawn(a_context);
	}
	void SwarmBossController::Start(Engine::GameObject::ObjectContext& /*a_context*/)
	{}
	void SwarmBossController::Release(Engine::GameObject::ObjectContext& a_context)
	{
		SequenceActor::Release(a_context);

		// サウンドインスタンスのプールはアプリ寿命なので、借りた側が必ず返す
		ReleaseCrySounds(a_context);
		ReleaseFlightSounds(a_context);

		// BGM の絞りは全体で1つなので、絞ったまま消えると次のシーンの BGM まで小さくなる
		if (m_isBgmDucked)
		{
			SequenceBgm::SetGlobalDuck(1.0f);
			m_isBgmDucked = false;
		}
		m_bgmDuck = 1.0f;

		// 鳴いている最中に消えても、画面の震えが残らないようにする
		m_roarWeight = 0.0f;
		if (a_context.pWorld && a_context.pWorld->HasResource<WorldResource::RadialBlurShakeResource>())
		{
			a_context.pWorld->RefResource<WorldResource::RadialBlurShakeResource>().Clear();
		}

		// 面の点光源は LightManager の席なので返す(フォグの点光源と暗さは積まなくなれば消える)
		m_deathLightRequest = {};
		m_deathLight = {};
		ReleaseDeathLight(a_context);
	}

	void SwarmBossController::Draw(Engine::GameObject::ObjectContext& a_context)
	{
		SequenceActor::Draw(a_context);

		SubmitDeathLight(a_context);
	}
	void SwarmBossController::Update(Engine::GameObject::ObjectContext& a_context)
	{
		if (!m_isSpawned || !a_context.pWorld) return;

		// 爆散した後はリーダーも小隊長も居ないので、行動は回さない
		if (!m_isBurst)
		{
			// デバッグキーで体力を減らす(減った体力は次のフレームの数え直しから効く)
			ApplyReservedDebugLowHealth(a_context);

			// 体力が一定値を切っていたら死亡へ、区切りを切っていたら小隊長の整理へ割り込む
			// (切り替わるのはこの後の行動の更新。死亡が先で、死亡中は整理しない)
			CheckDeath(a_context);
			CheckReorganize();

			// フェーズが変わっていれば、そのフェーズの最初の行動へ(割り込みが出ていればそちらが先)
			ApplyPhaseEntry();

			// リーダーの行動(入力を作る)
			UpdateLeaderBrain(a_context);
		}

		// 体を走る発光のウェーブ(書き込むのは BoidWaveSystem)
		UpdateWave(a_context);

		// 地面の近く・地面の中で炊く砂埃(炊くのは BoidGroundEffectSystem)
		UpdateGroundEffect(a_context);

		// リーダーが潜った / 出た瞬間の大きな砂埃
		UpdateBurrowEffect(a_context);

		// 体当たりのダメージ(触れたかを見るのは BoidContactDamageSystem)
		UpdateContactDamage(a_context);

		// 咆哮の画面の震え(震わせるのは RadialBlurShakeSystem)。爆散した後は行動が回らないので止める
		if (m_isBurst) m_roarWeight = 0.0f;
		UpdateRoarBlur(a_context);

		// BGM の絞り(爆散した後も、死亡で下げた値のまま)
		UpdateBgmDuck();

		// 死亡の光(爆散した後はここで消していく)
		UpdateDeathLight(a_context.dt);

		// 飛んでいるときのエフェクトと飛行音
		UpdateFlightEffect(a_context);
		UpdateFlightSound(a_context);

		// 残りの生存数(HP代わり)。印を数え直すだけ
		m_currentBoids = CountAliveBoids(a_context);
		if (m_currentBoids > 0) m_isBodyCounted = true;
	}

	//======================================================================================
	// リーダーの行動 : ステートマシンを回す
	//--------------------------------------------------------------------------------------
	// このクラスはプレイヤーのキーボード/マウスと同じ立場で、作るのは移動入力だけ。
	// 何をするかは各ステート(SwarmBossStates)。切り替え要求は次のフレームの PreUpdate で反映
	//======================================================================================
	void SwarmBossController::UpdateLeaderBrain(Engine::GameObject::ObjectContext& a_context)
	{
		SwarmBossStateContext _stateContext = {};
		_stateContext.pObject      = &a_context;
		_stateContext.pMachine     = &m_stateMachine;
		_stateContext.leaderEntity = m_leaderEntity;
		_stateContext.spawnPos     = m_spawnPos;
		_stateContext.pPhase       = &m_phases[m_phaseIndex];
		_stateContext.pPlatoonLeaders = &m_platoonLeaderEntities;
		_stateContext.wormLength      = GetWormLength();

		m_stateMachine.PreUpdate(_stateContext);
		m_stateMachine.Update(_stateContext);
		m_stateMachine.PostUpdate(_stateContext);

		//----------------------------------------------------------------------
		// 行動からの依頼(体を作り変えるのはこのクラス)
		//----------------------------------------------------------------------
		if (_stateContext.isRequestReorganize)
		{
			ReorganizePlatoons(a_context);

			// 体を組み直したこの瞬間に、次のフェーズへ移る
			AdvancePhase();
		}

		// 防御比率は依頼が変わったときだけ書き換える(依頼しない行動は既定の 1)
		if (_stateContext.bodyDefenseRatio != m_bodyDefenseRatio)
		{
			ApplyBodyDefense(a_context, _stateContext.bodyDefenseRatio);
		}

		// ウェーブの倍率(走らせるのは UpdateWave)
		m_waveSpeedScale = std::max(_stateContext.waveSpeedScale, 1e-3f);

		// 爆散(死亡の最後)。防御比率の書き換えより後に行う
		if (_stateContext.burst.isRequested)
		{
			BurstBody(a_context, _stateContext.burst);
		}

		// 死亡の光(今の値を決めるのは UpdateDeathLight、積むのは Draw)
		m_deathLightRequest = _stateContext.deathLight;

		// 鳴き声は頼まれた瞬間に鳴らし、画面の震えと BGM の倍率は覚えておく
		// (書くのは UpdateRoarBlur / UpdateBgmDuck)
		if (_stateContext.cry != ESwarmBossCry::None)
		{
			PlayCry(a_context, _stateContext.cry);
		}
		m_roarWeight = std::clamp(_stateContext.roarWeight, 0.0f, 1.0f);
		m_bgmDuck    = std::clamp(_stateContext.bgmDuck, 0.0f, 1.0f);

		// 胴回りの回転(頼まない行動は既定の 0 = 緩めて畳む)
		UpdateBodySpin(a_context, _stateContext.bodySpinRate);

		// 円陣(頼まない行動では解いて、列で追わせる)
		UpdateFormation(a_context, _stateContext.formation);
	}

	//======================================================================================
	// フェーズ
	//--------------------------------------------------------------------------------------
	// 進めるのは整理が体を組み直した瞬間(ReorganizePlatoons の直後)。
	// そのまま次の行動へ切り替えると整理の動き(まとまって落ち着く)が途中で切れるので、
	// 最初の行動へ入るのは整理が終わって徘徊へ戻ってから(ApplyPhaseEntry)
	//======================================================================================
	void SwarmBossController::AdvancePhase()
	{
		if (m_phaseIndex + 1 >= m_phases.size()) return;

		const uint32_t _endCount = m_phases[m_phaseIndex].GetEndReorganizeCount();
		if (_endCount == 0 || m_reorganizeCount < _endCount) return;

		++m_phaseIndex;
		m_isPhaseEntryPending = true;

		ENGINE_LOG("[SwarmBossController] %s へ移りました", GetPhaseDisplayName(m_phaseIndex));
	}

	void SwarmBossController::ApplyPhaseEntry()
	{
		if (!m_isPhaseEntryPending) return;

		// 死亡からは抜けないので、待っていた行動は捨てる
		if (m_isDying)
		{
			m_isPhaseEntryPending = false;
			return;
		}

		// 整理が終わって徘徊へ戻るまで待つ。割り込み(整理・死亡)の要求が出ていればそちらを先に通す
		if (m_stateMachine.GetCurrentState() != ESwarmBossState::RandomWalk) return;
		if (m_stateMachine.IsChangeRequested()) return;

		m_isPhaseEntryPending = false;

		const ESwarmBossState _entry = m_phases[m_phaseIndex].GetEntryState();
		if (_entry != ESwarmBossState::RandomWalk)
		{
			m_stateMachine.ReserveChangeState(_entry);
		}
	}

	//======================================================================================
	// 円陣 : 小隊長を渦巻きの置き場所へ並べる
	//--------------------------------------------------------------------------------------
	// 渦は面の上のアルキメデスの螺旋 r = a + bθ (θ : 0 〜 周回数 × 2π)。
	// 頭の小隊長を内側(θ = 0)、尾を外側に置き、体に沿って等間隔に並べる。
	// 等間隔にするため、弧の長さ s ≒ aθ + bθ²/2 から θ を逆算する
	//   θ = (-a + √(a² + 2bs)) / b
	// 並べる数は頭から joinRate の割合。残りの小隊長は前の相手を追う。
	//
	// 小隊長への書き込みは 100 体ぶんだけなので毎フレーム行う。頼まれなくなったら解く命令を一度書いて以降は書かない
	//======================================================================================
	void SwarmBossController::UpdateFormation(Engine::GameObject::ObjectContext& a_context, const SwarmBossFormationRequest& a_request)
	{
		if (!a_request.isRequested && !m_isFormationWritten) return;
		m_isFormationWritten = a_request.isRequested;

		if (!a_context.pWorld) return;
		auto& _world = *a_context.pWorld;

		const size_t _count = m_platoonLeaderEntities.size();
		if (_count == 0) return;

		// 頭から並べる数(頼まれていなければ 0 = 全員解く)
		const size_t _joinCount = a_request.isRequested
			? static_cast<size_t>(std::ceil(static_cast<float>(_count) * std::clamp(a_request.joinRate, 0.0f, 1.0f)))
			: 0;

		// 渦の面の軸
		Math::Vector3 _normal = a_request.normal;
		if (_normal.LengthSquared() <= 1e-6f) _normal = Math::Vector3(0.0f, 0.0f, 1.0f);
		_normal.Normalize();

		Math::Vector3 _u = {};
		Math::Vector3 _v = {};
		MakePlaneBasis(_normal, _u, _v);

		// 螺旋の形と、体に沿った全長
		const float _a        = std::max(a_request.innerRadius, 0.0f);
		const float _b        = std::max(a_request.ringSpacing, 0.0f) / DirectX::XM_2PI;
		const float _thetaMax = std::max(a_request.turns, 0.0f) * DirectX::XM_2PI;
		const float _length   = _a * _thetaMax + 0.5f * _b * _thetaMax * _thetaMax;

		for (size_t _i = 0; _i < _count; ++_i)
		{
			const Engine::ECS::Entity _platoon = m_platoonLeaderEntities[_i];
			if (!_world.IsAliveEntity(_platoon)) continue;
			if (!_world.HasComponent<Component::PlatoonFormationComponent>(_platoon)) continue;

			auto* _pFormation = _world.RefData<Component::PlatoonFormationComponent>(_platoon);
			if (_i >= _joinCount)
			{
				_pFormation->isActive = false;
				_pFormation->isLookAt = false;
				continue;
			}

			// 頭(0)から尾(1)への割合を、体に沿った長さへ
			const float _t = (_count > 1) ? static_cast<float>(_i) / static_cast<float>(_count - 1) : 0.0f;
			const float _s = _length * _t;

			float _theta = 0.0f;
			if (_b > 1e-4f)
			{
				_theta = (-_a + std::sqrt(_a * _a + 2.0f * _b * _s)) / _b;
			}
			else if (_a > 1e-4f)
			{
				_theta = _s / _a;	// 広がらない(ただの円)
			}

			const float _radius = _a + _b * _theta;
			const float _angle  = _theta + a_request.roll;
			const Math::Vector3 _pos = a_request.center + (_u * std::cos(_angle) + _v * std::sin(_angle)) * _radius;

			_pFormation->isActive = true;
			_pFormation->slotPos  = _pos;
			_pFormation->isLookAt = a_request.isLookAtTarget;
			_pFormation->lookDir  = a_request.lookTarget - _pos;
		}
	}

	//======================================================================================
	// 胴回りの回転
	//--------------------------------------------------------------------------------------
	// 速さは目標(最高速 × 頼まれた強さ)へ加速度で寄せる。上げるときは m_spinAcceleration、
	// 下げるときは m_spinDeceleration。上げるのが遅いほど「だんだん速くなる」感じが出る。
	// 輪の広がりは、頼まれていれば 1 へ、頼まれていなければ回転が止まるにつれて 0 へ寄せる
	// (回ったまま急に輪が消えないように)。
	//
	// 小隊長への書き込みは 100 体ぶんだけなので毎フレーム行う。止まりきったら 0 を一度書いて以降は書かない
	//======================================================================================
	void SwarmBossController::UpdateBodySpin(Engine::GameObject::ObjectContext& a_context, float a_requestRate)
	{
		const float _dt = a_context.dt;
		m_spinRequestRate = std::clamp(a_requestRate, 0.0f, 1.0f);

		//----------------------------------------------------------------------
		// 速さ : 目標へ加速度で寄せる
		//----------------------------------------------------------------------
		const float _goalSpeed = std::max(m_spinMaxSpeed, 0.0f) * m_spinRequestRate;
		if (m_spinSpeed < _goalSpeed)
		{
			m_spinSpeed = std::min(m_spinSpeed + std::max(m_spinAcceleration, 0.0f) * _dt, _goalSpeed);
		}
		else
		{
			m_spinSpeed = std::max(m_spinSpeed - std::max(m_spinDeceleration, 0.0f) * _dt, _goalSpeed);
		}

		m_spinAngle += m_spinSpeed * _dt;
		m_spinAngle  = std::remainder(m_spinAngle, DirectX::XM_2PI);	// 長く回っても精度が落ちないように畳む

		//----------------------------------------------------------------------
		// 輪の広がり : 頼まれていれば広げ、やめたら回転が落ちるのに合わせて畳む
		//----------------------------------------------------------------------
		float _goalRatio = (m_spinRequestRate > 0.0f) ? 1.0f : 0.0f;
		if (_goalRatio <= 0.0f && m_spinMaxSpeed > 0.0f)
		{
			// 緩めている最中は、速さの割合までしか畳まない
			_goalRatio = std::clamp(m_spinSpeed / m_spinMaxSpeed, 0.0f, 1.0f);
		}
		const float _step = std::max(m_spinRadiusRate, 0.0f) * _dt;
		m_spinRadiusRatio += std::clamp(_goalRatio - m_spinRadiusRatio, -_step, _step);

		//----------------------------------------------------------------------
		// 小隊長へ命令を書く
		//----------------------------------------------------------------------
		const bool _isSpinning = (m_spinRadiusRatio > 0.0f);
		if (!_isSpinning && !m_isSpinWritten) return;
		m_isSpinWritten = _isSpinning;

		if (!a_context.pWorld) return;
		auto& _world = *a_context.pWorld;

		const float _radius = std::max(m_spinRadius, 0.0f) * m_spinRadiusRatio;
		for (size_t _i = 0; _i < m_platoonLeaderEntities.size(); ++_i)
		{
			const Engine::ECS::Entity _platoon = m_platoonLeaderEntities[_i];
			if (!_world.IsAliveEntity(_platoon)) continue;
			if (!_world.HasComponent<Component::PlatoonSpinComponent>(_platoon)) continue;

			auto* _pSpin = _world.RefData<Component::PlatoonSpinComponent>(_platoon);
			_pSpin->angle  = m_spinAngle + m_spinTwist * static_cast<float>(_i);
			_pSpin->radius = _radius;
		}
	}

	//======================================================================================
	// 鳴き声
	//--------------------------------------------------------------------------------------
	// 種類ごとに1つ借りて、以降は同じものを頭から鳴らし直す。返すのは Release。
	// 大きな体のボスの声なので、どこに居ても同じ大きさで聞こえるよう 2D で鳴らす
	//======================================================================================
	void SwarmBossController::PlayCry(Engine::GameObject::ObjectContext& a_context, ESwarmBossCry a_cry)
	{
		if (!a_context.pServices || !a_context.pServices->pAudioManager) return;
		auto& _audio = *a_context.pServices->pAudioManager;

		const Core::GUID* _pGUID = nullptr;
		float _volume = 1.0f;
		Engine::Handle<Engine::Resource::SoundInstance>* _pHandle = nullptr;
		switch (a_cry)
		{
		case ESwarmBossCry::Roar:   _pGUID = &m_roarSoundGUID;      _volume = m_roarVolume;      _pHandle = &m_roarSoundHandle;      break;
		case ESwarmBossCry::Attack: _pGUID = &m_attackCrySoundGUID; _volume = m_attackCryVolume; _pHandle = &m_attackCrySoundHandle; break;
		case ESwarmBossCry::Death:  _pGUID = &m_deathCrySoundGUID;  _volume = m_deathCryVolume;  _pHandle = &m_deathCrySoundHandle;  break;
		default: return;
		}
		if (*_pGUID == Core::DEFAULT_GUID) return;

		if (!_audio.RefInstance(*_pHandle))
		{
			*_pHandle = _audio.CreateSoundInstance(*_pGUID, false);
		}

		if (auto* _pInstance = _audio.RefInstance(*_pHandle))
		{
			_pInstance->Stop();
			_pInstance->SetVolume(_volume);
			_pInstance->Play(false);
		}

		// 断末魔は攻撃の鳴き声と重ならないよう、鳴っていれば止める
		if (a_cry == ESwarmBossCry::Death)
		{
			if (auto* _pAttack = _audio.RefInstance(m_attackCrySoundHandle)) _pAttack->Stop();
		}
	}

	void SwarmBossController::ReleaseCrySounds(Engine::GameObject::ObjectContext& a_context)
	{
		if (a_context.pServices && a_context.pServices->pAudioManager)
		{
			auto& _audio = *a_context.pServices->pAudioManager;
			_audio.ReleaseSoundInstance(m_roarSoundHandle);
			_audio.ReleaseSoundInstance(m_attackCrySoundHandle);
			_audio.ReleaseSoundInstance(m_deathCrySoundHandle);
		}
		m_roarSoundHandle      = {};
		m_attackCrySoundHandle = {};
		m_deathCrySoundHandle  = {};
	}

	//======================================================================================
	// BGM の絞り
	//--------------------------------------------------------------------------------------
	// 絞りはシーケンスの BGM 全体で1つ(SequenceBgm::SetGlobalDuck)。
	// ポーズも同じ絞りを使い、閉じるときに 1 へ戻すので、絞っている間は毎フレーム送り直す
	// (同じ値なら向こうで何もしない)。戻すのは頼まれなくなったときと Release
	//======================================================================================
	void SwarmBossController::UpdateBgmDuck()
	{
		if (m_bgmDuck < 1.0f)
		{
			SequenceBgm::SetGlobalDuck(m_bgmDuck);
			m_isBgmDucked = true;
		}
		else if (m_isBgmDucked)
		{
			SequenceBgm::SetGlobalDuck(1.0f);
			m_isBgmDucked = false;
		}
	}

	//======================================================================================
	// 飛んでいるか
	//--------------------------------------------------------------------------------------
	// 地面との関係は SearchGroundSystem が書く。レイ(上下 200m)が地面に届かないときは、
	// 生成位置(地表あたり)より上なら空高く、下なら地中深くとみなす
	//======================================================================================
	bool SwarmBossController::IsPlatoonFlying(Engine::ECS::World& a_world, Engine::ECS::Entity a_platoon) const
	{
		if (!a_world.HasComponent<Component::SearchGroundComponent>(a_platoon)) return true;

		const Component::SearchGroundComponent& _ground = *a_world.RefData<Component::SearchGroundComponent>(a_platoon);
		if (_ground.isFoundGround) return _ground.isUnderGround == 0;

		if (!a_world.HasComponent<Component::LocalTransformComponent>(a_platoon)) return true;
		return a_world.RefData<Component::LocalTransformComponent>(a_platoon)->pos.y >= m_spawnPos.y;
	}

	//======================================================================================
	// 飛んでいるときのエフェクト
	//--------------------------------------------------------------------------------------
	// エフェクトは生成のときに付けてある(CreatePlatoonLeaders)。ここは再生の入り切りだけ。
	// 止めても出した粒は寿命まで残るので、潜った瞬間にパッと消えたりはしない
	//======================================================================================
	void SwarmBossController::UpdateFlightEffect(Engine::GameObject::ObjectContext& a_context)
	{
		if (!a_context.pWorld) return;
		auto& _world = *a_context.pWorld;

		for (const Engine::ECS::Entity _platoon : m_platoonLeaderEntities)
		{
			if (!_world.IsAliveEntity(_platoon)) continue;
			if (!_world.HasComponent<Component::EffectPlayRequestComponent>(_platoon)) continue;

			_world.RefData<Component::EffectPlayRequestComponent>(_platoon)->isPlay = IsPlatoonFlying(_world, _platoon);
		}
	}

	//======================================================================================
	// 飛行音
	//--------------------------------------------------------------------------------------
	// 鳴らす場所は、今の小隊長の並びから頭〜尾へ均等に選ぶ(整理で数が減っても選び直す)。
	// 音量は地上なら m_flightSoundVolume、地中ならその m_flightSoundUnderRatio 倍へなだらかに寄せる。
	// 爆散して小隊長が居なくなったら 0 へ下げていき、消えきったら返す
	//======================================================================================
	void SwarmBossController::UpdateFlightSound(Engine::GameObject::ObjectContext& a_context)
	{
		if (!a_context.pWorld || !a_context.pServices || !a_context.pServices->pAudioManager) return;
		auto& _world = *a_context.pWorld;
		auto& _audio = *a_context.pServices->pAudioManager;

		const size_t _platoonCount = m_platoonLeaderEntities.size();

		//----------------------------------------------------------------------
		// 借りる(鳴らす場所の数が変わったら借り直す)
		//----------------------------------------------------------------------
		const size_t _emitterCount = (m_flightSoundGUID == Core::DEFAULT_GUID) ? 0 : m_flightSoundEmitterCount;
		if (m_flightSoundHandles.size() != _emitterCount)
		{
			ReleaseFlightSounds(a_context);
		}
		if (m_flightSoundHandles.empty() && _emitterCount > 0 && _platoonCount > 0 && !m_isBurst && !m_isFlightSoundFailed)
		{
			m_flightSoundHandles.resize(_emitterCount);
			m_flightSoundVolumes.assign(_emitterCount, 0.0f);
			for (size_t _k = 0; _k < _emitterCount; ++_k)
			{
				m_flightSoundHandles[_k] = _audio.CreateSoundInstance(m_flightSoundGUID, true);
				auto* _pInstance = _audio.RefInstance(m_flightSoundHandles[_k]);
				if (!_pInstance)
				{
					m_isFlightSoundFailed = true;
					continue;
				}

				// 0 から上げていく(いきなり鳴り出さない)
				_pInstance->SetCurveDistanceScaler(std::max(m_flightSoundDistanceScaler, 0.01f));
				_pInstance->SetVolume(0.0f);
				_pInstance->Play3D(m_spawnPos, true);
				_pInstance->SetVolume(0.0f);	// Play3D の後に入れ直す(鳴らし直しで音量が戻るため)
			}
		}
		if (m_flightSoundHandles.empty()) return;

		//----------------------------------------------------------------------
		// 場所と音量
		//----------------------------------------------------------------------
		const float _step = std::max(m_flightSoundFadeRate, 0.0f) * a_context.dt;
		bool _isAnySounding = false;
		for (size_t _k = 0; _k < m_flightSoundHandles.size(); ++_k)
		{
			auto* _pInstance = _audio.RefInstance(m_flightSoundHandles[_k]);
			if (!_pInstance) continue;

			float _target = 0.0f;
			if (_platoonCount > 0)
			{
				// 頭から尾へ均等に選ぶ(1か所なら真ん中)
				const size_t _count = m_flightSoundHandles.size();
				const size_t _index = (_count <= 1)
					? _platoonCount / 2
					: (_k * (_platoonCount - 1) + (_count - 1) / 2) / (_count - 1);

				const Engine::ECS::Entity _platoon = m_platoonLeaderEntities[std::min(_index, _platoonCount - 1)];
				if (_world.IsAliveEntity(_platoon) && _world.HasComponent<Component::LocalTransformComponent>(_platoon))
				{
					_pInstance->SetPos(_world.RefData<Component::LocalTransformComponent>(_platoon)->pos);

					_target = std::max(m_flightSoundVolume, 0.0f);
					if (!IsPlatoonFlying(_world, _platoon)) _target *= std::clamp(m_flightSoundUnderRatio, 0.0f, 1.0f);
				}
			}

			float& _volume = m_flightSoundVolumes[_k];
			const float _next = _volume + std::clamp(_target - _volume, -_step, _step);
			if (_next != _volume)
			{
				_volume = _next;
				_pInstance->SetVolume(_volume);
			}
			if (_volume > 0.001f) _isAnySounding = true;
		}

		// 爆散した後、消えきったら返す
		if (m_isBurst && !_isAnySounding)
		{
			ReleaseFlightSounds(a_context);
		}
	}

	void SwarmBossController::ReleaseFlightSounds(Engine::GameObject::ObjectContext& a_context)
	{
		if (a_context.pServices && a_context.pServices->pAudioManager)
		{
			for (const auto& _handle : m_flightSoundHandles)
			{
				a_context.pServices->pAudioManager->ReleaseSoundInstance(_handle);
			}
		}
		m_flightSoundHandles.clear();
		m_flightSoundVolumes.clear();
	}

	//======================================================================================
	// 咆哮 : 画面の震え
	//--------------------------------------------------------------------------------------
	// 頼まれていない間も 0 を書く(書きっぱなしにすると震えが残る)
	//======================================================================================
	void SwarmBossController::UpdateRoarBlur(Engine::GameObject::ObjectContext& a_context)
	{
		if (!a_context.pWorld) return;
		if (!a_context.pWorld->HasResource<WorldResource::RadialBlurShakeResource>()) return;

		auto& _res = a_context.pWorld->RefResource<WorldResource::RadialBlurShakeResource>();
		_res.weight         = m_roarWeight;
		_res.strength       = m_roarBlurStrength;
		_res.strengthJitter = m_roarBlurStrengthJitter;
		_res.centerJitter   = m_roarBlurCenterJitter;
		_res.frequency      = m_roarBlurFrequency;
	}

	//======================================================================================
	// 死亡 : 体力が一定値を切ったか
	//--------------------------------------------------------------------------------------
	// 死亡の行動は徘徊へ戻らない。小隊長の整理の最中でも割り込む。
	// 死亡中かどうかは「今のステートが死亡か」で見る。デバッグで死亡へ入れたときも
	// 死亡中として扱い、デバッグで抜けたときは体力が足りていれば元に戻る
	//======================================================================================
	void SwarmBossController::CheckDeath(Engine::GameObject::ObjectContext& a_context)
	{
		bool _isDying = (m_stateMachine.GetCurrentState() == ESwarmBossState::Death);

		// 体力が一定値を切ったら死亡へ(まとめる体が無ければ入らない)
		if (!_isDying && m_deathHp > 0 && m_currentBoids > 0 && m_currentBoids <= m_deathHp)
		{
			m_stateMachine.ReserveChangeState(ESwarmBossState::Death);
			_isDying = true;
		}

		// 爆散までの間に読み込みを済ませておく
		if (_isDying && !m_isDying) RequestLoadBurstEffect(a_context);

		m_isDying = _isDying;
	}

	//======================================================================================
	// デバッグキー : 体力を死亡の手前まで減らす
	//--------------------------------------------------------------------------------------
	// 体力は生きているボイドの数なので、ボイドを尾の小隊のものから消す(頭の形は崩さない)。
	// 残すのは「死亡の体力 + DEBUG_LOW_HEALTH_MARGIN」。数発撃てば死亡の行動へ入る。
	//
	// 撃ち落としたことにはしない(死亡エフェクトもスコアも出さない)。一度に数千体を
	// 落とすと、ボイドごとの死亡エフェクトがまとめて出て重くなるため。消えた後は
	// いつもどおり区切りを越えたことになり、小隊長の整理(Reorganize)が走って体を組み直す。
	// 死亡の行動に入った後と、まだ出ていないときは何もしない
	//======================================================================================
	void SwarmBossController::ApplyReservedDebugLowHealth(Engine::GameObject::ObjectContext& a_context)
	{
		const Game::DebugCommands* _pCommands = WorldResource::DebugCommandResource::FindCommands(a_context.pWorld);
		if (!_pCommands || !_pCommands->isBossLowHealthReserved) return;
		if (m_isDying) return;

		const uint32_t _keep = m_deathHp + DEBUG_LOW_HEALTH_MARGIN;
		const uint32_t _alive = CountAliveBoids(a_context);
		if (_alive <= _keep) return;

		// 体のボイド(切り離したミサイルは除く)を小隊の番号と一緒に集める
		struct BoidEntry
		{
			Engine::ECS::Entity entity = Engine::ECS::Limits::INVALID_ENTITY;
			int platoonIndex = 0;
		};
		std::vector<BoidEntry> _boids = {};
		_boids.reserve(_alive);

		auto& _world = *a_context.pWorld;
		const Core::GUID _self = GetGUID();
		_world.ForEach<const Engine::ECS::ActiveTag, const Component::SwarmBossBoidTag, const Component::SpawnerComponent, const Component::BoidMembershipComponent>(
			[&](
				Engine::ECS::Chunk* a_pChunk,
				uint32_t a_count,
				const Engine::ECS::ActiveTag*,
				const Component::SwarmBossBoidTag*,
				const Component::SpawnerComponent* a_spawnerArray,
				const Component::BoidMembershipComponent*)
			{
				for (uint32_t _i = 0; _i < a_count; ++_i)
				{
					if (a_spawnerArray[_i].spawnerGUID != _self) continue;

					const Engine::ECS::Entity _entity = a_pChunk->entityData[_i];
					if (Component::IsDeadEntity(_world, _entity)) continue;

					_boids.push_back({ _entity, a_spawnerArray[_i].waveIndex });
				}
			}
		);

		// 尾(小隊の番号が大きい方)から消す
		std::stable_sort(_boids.begin(), _boids.end(),
			[](const BoidEntry& a_l, const BoidEntry& a_r) { return a_l.platoonIndex > a_r.platoonIndex; });

		const size_t _removeCount = (std::min)(_boids.size(), static_cast<size_t>(_alive - _keep));
		for (size_t _i = 0; _i < _removeCount; ++_i)
		{
			_world.ReserveReleaseEntity(_boids[_i].entity);
		}

		ENGINE_LOG("[SwarmBossController] 体力を %u → %u へ減らしました",
			_alive, _alive - static_cast<uint32_t>(_removeCount));
	}

	void SwarmBossController::RequestLoadBurstEffect(Engine::GameObject::ObjectContext& a_context)
	{
		if (m_burstEffectRef.IsValid() || m_burstEffectGUID == Core::DEFAULT_GUID) return;
		if (!a_context.pServices || !a_context.pServices->pResourceManager) return;

		m_burstEffectRef = a_context.pServices->pResourceManager->RequestLoad<Engine::Resource::EffectAsset>(m_burstEffectGUID);
	}
}
