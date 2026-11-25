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

//==========================================================================================
// SwarmBossController の死亡 : 体の爆散と、死亡の光
//==========================================================================================
namespace App::Object
{
	using namespace SwarmBossShared;

	namespace
	{
		//----------------------------------------------------------------------
		// シグネチャ変更の予約へ、コンポーネントの初期値を積む(持っている / 足すものだけ)
		//----------------------------------------------------------------------
		template<typename T>
		void SetCommandData(Engine::ECS::World& a_world, Engine::ECS::ChangeEntityCmd& a_cmd, const T& a_value)
		{
			const auto _id = a_world.GetCompTypeID<T>();
			if (!a_cmd.toSig.test(_id)) return;

			const auto* _pBytes = reinterpret_cast<const uint8_t*>(&a_value);
			a_cmd.dataMap[_id] = std::vector<uint8_t>(_pBytes, _pBytes + sizeof(T));
		}
	}

	//======================================================================================
	// 死亡 : 体を爆散させる
	//--------------------------------------------------------------------------------------
	// 体のボイド(群れの部品を持つもの。飛んでいるミサイルは対象外)から群れの部品を外し、
	// 中心から外向き(少し上寄り)の速度を持つ SwarmBurstComponent を付ける。
	// 付け外しは1件の変更にまとめて予約する(反映は次の BeginFrame)。
	//   ・加減速を 0 にし、実速度にも初速を入れておく(爆発なので一気に飛び出させる)
	//   ・発光は爆散の色へ、防御比率は 1 へ(落とすのは自分へのダメージなので、0 だと落ちられない)
	// リーダーと小隊長は消す。どちらもモデルを持たないので見た目は変わらない。
	//======================================================================================
	void SwarmBossController::BurstBody(Engine::GameObject::ObjectContext& a_context, const SwarmBossBurstRequest& a_request)
	{
		auto& _world = *a_context.pWorld;

		struct BoidEntry
		{
			Engine::ECS::Entity entity = Engine::ECS::Limits::INVALID_ENTITY;
			Math::Vector3 pos = {};
		};
		std::vector<BoidEntry> _boids = {};
		_boids.reserve(m_currentBoids);

		const Core::GUID _self = GetGUID();
		_world.ForEach<const Component::SwarmBossBoidTag, const Component::SpawnerComponent, const Component::LocalTransformComponent, const Component::BoidSteeringParamsComponent>(
			[&](
				Engine::ECS::Chunk* a_pChunk,
				uint32_t a_count,
				const Component::SwarmBossBoidTag*,
				const Component::SpawnerComponent* a_spawnerArray,
				const Component::LocalTransformComponent* a_trsArray,
				const Component::BoidSteeringParamsComponent*)
			{
				for (uint32_t _i = 0; _i < a_count; ++_i)
				{
					if (a_spawnerArray[_i].spawnerGUID != _self) continue;
					_boids.push_back({ a_pChunk->entityData[_i], a_trsArray[_i].pos });
				}
			}
		);

		const Engine::ECS::ComponentTypeID _removeIDs[] =
		{
			_world.GetCompTypeID<Component::BoidSteeringParamsComponent>(),
			_world.GetCompTypeID<Component::FollowTargetComponent>(),
			_world.GetCompTypeID<Component::BoidWaveStateComponent>(),
			_world.GetCompTypeID<Component::BoidContactDamageComponent>(),
		};
		const auto _burstID = _world.GetCompTypeID<Component::SwarmBurstComponent>();

		const float _speedMin = std::min(a_request.speedMin, a_request.speedMax);
		const float _speedMax = std::max(a_request.speedMin, a_request.speedMax);
		const float _lifeMin  = std::min(a_request.lifeMin, a_request.lifeMax);
		const float _lifeMax  = std::max(a_request.lifeMin, a_request.lifeMax);

		for (const BoidEntry& _entry : _boids)
		{
			// 中心から外へ、少し上寄りに。中心ぴったりなら適当な向きへ
			Math::Vector3 _dir = _entry.pos - a_request.center;
			if (_dir.LengthSquared() <= 1e-6f) _dir = RandomInSphere(1.0f);
			if (_dir.LengthSquared() <= 1e-6f) _dir = Math::Vector3::Up();
			_dir.Normalize();
			_dir += Math::Vector3::Up() * std::max(a_request.upBias, 0.0f);
			_dir.Normalize();

			Component::SwarmBurstComponent _burst = {};
			_burst.velocity = _dir * Math::Random::Float(_speedMin, _speedMax);
			_burst.timer    = Math::Random::Float(_lifeMin, _lifeMax);
			_burst.gravity  = a_request.gravity;
			_burst.drag     = std::max(a_request.drag, 0.0f);

			Engine::ECS::ChangeEntityCmd _cmd = {};
			_cmd.entity = _entry.entity;
			_cmd.toSig  = _world.GetSignature(_entry.entity);
			for (const auto _id : _removeIDs) _cmd.toSig.reset(_id);
			_cmd.toSig.set(_burstID);

			SetCommandData(_world, _cmd, _burst);

			Component::EmissiveOverrideComponent _emissive = {};
			_emissive.emissiveColor     = a_request.color;
			_emissive.emissiveIntensity = a_request.intensity;
			_emissive.isOverride        = true;
			SetCommandData(_world, _cmd, _emissive);

			Component::DefenseRatioComponent _defense = {};
			_defense.ratio = 1.0f;
			SetCommandData(_world, _cmd, _defense);

			Component::ActualVelocityComponent _actual = {};
			_actual.value = _burst.velocity;
			SetCommandData(_world, _cmd, _actual);

			if (_world.HasComponent<Component::MovementParamsComponent>(_entry.entity))
			{
				Component::MovementParamsComponent _move = *_world.RefData<Component::MovementParamsComponent>(_entry.entity);
				_move.acceleration = 0.0f;
				_move.deceleration = 0.0f;
				SetCommandData(_world, _cmd, _move);
			}

			_world.ReserveChangeSignature(std::move(_cmd));
		}

		//----------------------------------------------------------------------
		// 骨組み(リーダー・小隊長)を消す。消した後は ID が使い回されるので握っている値も捨てる
		//----------------------------------------------------------------------
		for (const Engine::ECS::Entity _platoon : m_platoonLeaderEntities)
		{
			if (_world.IsAliveEntity(_platoon)) _world.ReserveReleaseEntity(_platoon);
		}
		m_platoonLeaderEntities.clear();

		if (_world.IsAliveEntity(m_leaderEntity)) _world.ReserveReleaseEntity(m_leaderEntity);
		m_leaderEntity = Engine::ECS::Limits::INVALID_ENTITY;

		//----------------------------------------------------------------------
		// 中心に大きな爆発(出し切ったら自分から消える)
		//----------------------------------------------------------------------
		if (m_burstEffectGUID != Core::DEFAULT_GUID && m_burstEffectScale > 0.0f)
		{
			App::Utility::ReserveSpawnEffectAt(_world, m_burstEffectGUID, a_request.center, true, {}, m_burstEffectScale);
		}

		m_isBurst = true;
	}

	//======================================================================================
	// 死亡の光 : 今の値
	//--------------------------------------------------------------------------------------
	// 爆散するまでは行動(Death)が毎フレーム頼んだ値をそのまま使う(頼まれなければ消える)。
	// 爆散した後は行動が回らないので、最後に頼まれた値から消していく。
	//   光   : 閃光(burstFlashScale 倍)から lightFadeOutTime 秒で 0 へ(2乗で速く落ちる)
	//   暗さ : moodFadeOutTime 秒で戻す(なめらかに)
	//======================================================================================
	void SwarmBossController::UpdateDeathLight(float a_dt)
	{
		if (!m_isBurst)
		{
			m_deathLight = m_deathLightRequest;
			m_deathLightBurstTime = 0.0f;
			return;
		}

		m_deathLight = m_deathLightRequest;
		if (!m_deathLightRequest.isRequested) return;

		const float _time = m_deathLightBurstTime;
		m_deathLightBurstTime += a_dt;

		const float _lightRest = (m_deathLightRequest.lightFadeOutTime > 0.0f)
			? std::clamp(1.0f - _time / m_deathLightRequest.lightFadeOutTime, 0.0f, 1.0f)
			: 0.0f;
		m_deathLight.intensity = m_deathLightRequest.intensity * m_deathLightRequest.burstFlashScale * _lightRest * _lightRest;

		const float _moodRest = (m_deathLightRequest.moodFadeOutTime > 0.0f)
			? std::clamp(1.0f - _time / m_deathLightRequest.moodFadeOutTime, 0.0f, 1.0f)
			: 0.0f;
		m_deathLight.moodWeight = m_deathLightRequest.moodWeight * (_moodRest * _moodRest * (3.0f - 2.0f * _moodRest));

		// 消えきったら頼むのをやめる(面の点光源の席も返る)
		if (m_deathLight.intensity <= 0.0f && m_deathLight.moodWeight <= 0.0f)
		{
			m_deathLightRequest.isRequested = false;
			m_deathLight.isRequested = false;
		}
	}

	//======================================================================================
	// 死亡の光 : 描画へ積む
	//--------------------------------------------------------------------------------------
	// フォグの点光源と暗さは今フレームだけ効くので、点けている間は毎フレーム積む。
	// 面の点光源は LightManager の席を借りているので、消したら返す
	//======================================================================================
	void SwarmBossController::SubmitDeathLight(Engine::GameObject::ObjectContext& a_context)
	{
		if (!a_context.pServices || !a_context.pServices->pMainEngine) return;
		auto* _pGE = a_context.pServices->pMainEngine->RefGraphicsEngine();
		if (!_pGE) return;

		if (!m_deathLight.isRequested)
		{
			ReleaseDeathLight(a_context);
			return;
		}

		const auto& _light = m_deathLight;
		const bool _isLightOn = (_light.intensity > 0.0f) && (_light.range > 0.0f);

		//----------------------------------------------------------------------
		// フォグの点光源(光の筋)
		//----------------------------------------------------------------------
		if (_isLightOn)
		{
			Engine::Graphics::FogPointLightCB _fogLight = {};
			_fogLight.position        = _light.center;
			_fogLight.range           = _light.range;
			_fogLight.color           = _light.color;
			_fogLight.intensity       = _light.intensity;
			_fogLight.enable          = 1;
			_fogLight.shadowStepCount = _light.shadowStepCount;
			_pGE->RefSceneView()->SetFogPointLight(_fogLight);

			// 影に使う体をレイトレのワールドへ
			if (_light.shadowStepCount > 0) RegisterBodyToRayWorld(a_context);
		}

		//----------------------------------------------------------------------
		// 面(地面・体)を照らす点光源
		//----------------------------------------------------------------------
		auto* _pLightManager = _pGE->RefLightManager();
		const float _surfaceBrightness = _light.intensity * _light.surfaceScale;
		if (_isLightOn && _surfaceBrightness > 0.0f)
		{
			if (!m_deathLightHandle.IsValid()) m_deathLightHandle = _pLightManager->AllocatePL();

			if (auto* _pPoint = _pLightManager->RefLight(m_deathLightHandle))
			{
				_pPoint->pos        = _light.center;
				_pPoint->brightness = _surfaceBrightness;
				_pPoint->color      = Math::Color(_light.color.x, _light.color.y, _light.color.z, 1.0f);
				_pPoint->range      = _light.range;
			}
		}
		else
		{
			ReleaseDeathLight(a_context);
		}

		//----------------------------------------------------------------------
		// 空間の暗さとフォグ
		//----------------------------------------------------------------------
		if (_light.moodWeight > 0.0f && a_context.pServices->pSceneManager)
		{
			Engine::Scene::SceneAmbientMood _mood = {};
			_mood.weight                = _light.moodWeight;
			_mood.lightScale            = _light.moodLightScale;
			_mood.fogDensity            = _light.moodFogDensity;
			_mood.fogCompositeIntensity = _light.moodFogComposite;
			a_context.pServices->pSceneManager->RequestAmbientMood(_mood);
		}
	}

	//======================================================================================
	// 死亡の光 : 体をレイトレのワールドへ載せる
	//--------------------------------------------------------------------------------------
	// 点光源の影は、球にまとまった体の隙間から光をこぼすためのもの。
	// ボイドのプレハブには RayTag を付けていない(普段は載せない)ので、点けている間だけここで載せる。
	// ワールドは毎フレーム描画の初めに空になるので、描画の中(Draw)で毎フレーム載せ直す。
	// RayTag を持つものは ModelDrawSystem が載せるので、二重にしない
	//======================================================================================
	void SwarmBossController::RegisterBodyToRayWorld(Engine::GameObject::ObjectContext& a_context)
	{
		if (!a_context.pWorld || !a_context.pServices || !a_context.pServices->pRayEngine) return;

		auto& _world = *a_context.pWorld;
		auto& _rayEngine = *a_context.pServices->pRayEngine;
		const Core::GUID _self = GetGUID();

		_world.ForEach<const Engine::ECS::ActiveTag, const Component::SwarmBossBoidTag, const Component::SpawnerComponent,
			const Component::ModelComponent, const Component::WorldMatrixComponent>(
			[&_world, &_rayEngine, &_self](
				Engine::ECS::Chunk* a_pChunk,
				uint32_t a_count,
				const Engine::ECS::ActiveTag* /*a_activeTagArray*/,
				const Component::SwarmBossBoidTag* /*a_boidTagArray*/,
				const Component::SpawnerComponent* a_spawnerArray,
				const Component::ModelComponent* a_modelArray,
				const Component::WorldMatrixComponent* a_worldMatArray)
			{
				// チャンクは同じ構成のものだけが並ぶので、1体目で見れば足りる
				if (a_count == 0 || _world.HasComponent<Component::RayTag>(a_pChunk->entityData[0])) return;

				for (uint32_t _i = 0; _i < a_count; ++_i)
				{
					if (a_spawnerArray[_i].spawnerGUID != _self) continue;

					const auto& _model = a_modelArray[_i];
					_rayEngine.RegisterModel(
						a_worldMatArray[_i].worldMat,
						_model.handle,
						_model.colorScale,
						_model.emissiveScale,
						_model.GetEmissiveAdd());
				}
			}
		);
	}

	void SwarmBossController::ReleaseDeathLight(Engine::GameObject::ObjectContext& a_context)
	{
		if (!m_deathLightHandle.IsValid()) return;

		if (a_context.pServices && a_context.pServices->pMainEngine)
		{
			if (auto* _pGE = a_context.pServices->pMainEngine->RefGraphicsEngine())
			{
				_pGE->RefLightManager()->RemoveLight(m_deathLightHandle);
			}
		}
		m_deathLightHandle = {};
	}
}
