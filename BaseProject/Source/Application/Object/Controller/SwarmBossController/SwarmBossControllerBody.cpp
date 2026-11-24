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
// SwarmBossController の体 : 小隊長の整理・防御・発光のウェーブ・体当たり・潜りと砂埃
//==========================================================================================
namespace App::Object
{
	using namespace SwarmBossShared;

	//======================================================================================
	// 小隊長の整理 : 体力が区切りを切ったか
	//--------------------------------------------------------------------------------------
	// 区切りは「最大体力から m_reorganizeHpInterval 減るごと」。一度に複数の区切りを
	// 越えていても整理は1回(越えた数はまとめて進める)。
	// 整理の最中は割り込まない。その間に落ちたぶん(飛んでいるミサイルなど)は、
	// 整理が終わった後の判定で拾う
	//======================================================================================
	void SwarmBossController::CheckReorganize()
	{
		if (m_reorganizeHpInterval == 0 || m_maxBoid == 0) return;
		if (m_currentBoids == 0) return;	// 倒された
		if (m_isDying) return;				// 死亡の行動からは抜けない
		if (m_stateMachine.GetCurrentState() == ESwarmBossState::Reorganize) return;

		const uint32_t _lost  = m_maxBoid - std::min(m_currentBoids, m_maxBoid);
		const uint32_t _steps = _lost / m_reorganizeHpInterval;
		if (_steps <= m_reorganizeCount) return;

		m_reorganizeCount = _steps;
		m_stateMachine.ReserveChangeState(ESwarmBossState::Reorganize);
	}

	//======================================================================================
	// 小隊長の整理 : 小隊長を減らして、ボイドを割り当て直す
	//--------------------------------------------------------------------------------------
	// 残す数 = 最大数 × 今の体力 / 最大体力(切り上げ。1体以上、今の数以下)。
	// 減らすのは尾の側から。一つ前の相手(preLeader)の繋がりが切れないようにするため。
	//
	// ボイドは「元の小隊長の並び順」で並べてから、残った小隊長へ頭から均等に配る。
	// 頭の方に居たボイドは頭の方の小隊長へ付くので、体の中を大きく横切らずに済む。
	// 減らした小隊長に付いていたボイドは尾の小隊長へ寄る。
	// 切り離したミサイル(群れの部品を外したもの)は対象にしない。
	//
	// 1回きりの処理なので、ここで全ボイドを走査する(毎フレームはしない)
	//======================================================================================
	void SwarmBossController::ReorganizePlatoons(Engine::GameObject::ObjectContext& a_context)
	{
		auto& _world = *a_context.pWorld;

		// 生きている小隊長だけを、頭からの並びのまま残す
		std::vector<Engine::ECS::Entity> _platoons = {};
		_platoons.reserve(m_platoonLeaderEntities.size());
		for (const Engine::ECS::Entity _platoon : m_platoonLeaderEntities)
		{
			if (_world.IsAliveEntity(_platoon)) _platoons.push_back(_platoon);
		}
		if (_platoons.empty() || m_maxBoid == 0) return;

		// 元の並び順(頭から何番目か)。ボイドを並べるのに使う
		std::unordered_map<Engine::ECS::Entity, size_t> _oldOrder = {};
		for (size_t _i = 0; _i < _platoons.size(); ++_i) _oldOrder.emplace(_platoons[_i], _i);

		//----------------------------------------------------------------------
		// 残す数を決めて、尾から減らす
		//----------------------------------------------------------------------
		const uint32_t _alive = CountAliveBoids(a_context);
		const double _rate = static_cast<double>(_alive) / static_cast<double>(m_maxBoid);
		size_t _keep = static_cast<size_t>(std::ceil(static_cast<double>(m_maxPlatoonLeader) * _rate));
		_keep = std::clamp<size_t>(_keep, 1, _platoons.size());

		for (size_t _i = _keep; _i < _platoons.size(); ++_i)
		{
			_world.ReserveReleaseEntity(_platoons[_i]);
		}
		_platoons.resize(_keep);
		m_platoonLeaderEntities = _platoons;

		// 体の長さ = 最後尾になった小隊長の位置(ウェーブを捨てる位置に使う)
		m_tailAlongWorm = 0.0f;
		if (_world.HasComponent<Component::PlatoonLeaderComponent>(_platoons.back()))
		{
			m_tailAlongWorm = _world.RefData<Component::PlatoonLeaderComponent>(_platoons.back())->distanceAlongWorm;
		}

		//----------------------------------------------------------------------
		// ボイドを元の並び順で集める(群れの部品を持つもの = ミサイルでないもの)
		//----------------------------------------------------------------------
		struct BoidEntry
		{
			Engine::ECS::Entity entity = Engine::ECS::Limits::INVALID_ENTITY;
			size_t order = 0;	// 元の小隊長の並び順(分からなければ最後)
		};
		std::vector<BoidEntry> _boids = {};
		_boids.reserve(m_currentBoids);

		const Core::GUID _self = GetGUID();
		_world.ForEach<const Component::SwarmBossBoidTag, const Component::SpawnerComponent, const Component::BoidMembershipComponent, const Component::BoidSteeringParamsComponent>(
			[&](
				Engine::ECS::Chunk* a_pChunk,
				uint32_t a_count,
				const Component::SwarmBossBoidTag*,
				const Component::SpawnerComponent* a_spawnerArray,
				const Component::BoidMembershipComponent* a_memberArray,
				const Component::BoidSteeringParamsComponent*)
			{
				for (uint32_t _i = 0; _i < a_count; ++_i)
				{
					if (a_spawnerArray[_i].spawnerGUID != _self) continue;

					const auto _it = _oldOrder.find(a_memberArray[_i].platoonID);
					const size_t _order = (_it != _oldOrder.end()) ? _it->second : _oldOrder.size();
					_boids.push_back({ a_pChunk->entityData[_i], _order });
				}
			}
		);
		if (_boids.empty()) return;

		std::stable_sort(_boids.begin(), _boids.end(),
			[](const BoidEntry& a_l, const BoidEntry& a_r) { return a_l.order < a_r.order; });

		//----------------------------------------------------------------------
		// 残った小隊長へ頭から均等に配る(走査が終わってから書く)
		//----------------------------------------------------------------------
		for (size_t _i = 0; _i < _boids.size(); ++_i)
		{
			const size_t _index = _i * _platoons.size() / _boids.size();
			const Engine::ECS::Entity _boid = _boids[_i].entity;

			_world.RefData<Component::BoidMembershipComponent>(_boid)->platoonID = _platoons[_index];

			if (_world.HasComponent<Component::FollowTargetComponent>(_boid))
			{
				auto* _pFollow = _world.RefData<Component::FollowTargetComponent>(_boid);
				_pFollow->target = _platoons[_index];
			}
			if (_world.HasComponent<Component::SpawnerComponent>(_boid))
			{
				_world.RefData<Component::SpawnerComponent>(_boid)->waveIndex = static_cast<int>(_index);
			}
		}
	}

	//======================================================================================
	// 体(ボイド)の防御比率を書き換える
	//--------------------------------------------------------------------------------------
	// 切り離したミサイルは 1 のまま(0 にすると自爆のダメージも 0 になって落ちられない)
	//======================================================================================
	void SwarmBossController::ApplyBodyDefense(Engine::GameObject::ObjectContext& a_context, float a_ratio)
	{
		auto& _world = *a_context.pWorld;
		const Core::GUID _self = GetGUID();

		_world.ForEach<const Component::SwarmBossBoidTag, const Component::SpawnerComponent, Component::DefenseRatioComponent>(
			[&](
				Engine::ECS::Chunk* a_pChunk,
				uint32_t a_count,
				const Component::SwarmBossBoidTag*,
				const Component::SpawnerComponent* a_spawnerArray,
				Component::DefenseRatioComponent* a_defenseArray)
			{
				for (uint32_t _i = 0; _i < a_count; ++_i)
				{
					if (a_spawnerArray[_i].spawnerGUID != _self) continue;

					const bool _isMissile = _world.HasComponent<Component::SwarmMissileComponent>(a_pChunk->entityData[_i]);
					a_defenseArray[_i].ratio = _isMissile ? 1.0f : a_ratio;
				}
			}
		);

		m_bodyDefenseRatio = a_ratio;
	}

	//======================================================================================
	// 体を走る発光のウェーブ
	//--------------------------------------------------------------------------------------
	// 周期が来たら頭(0m)から新しく出し、毎フレーム尾へ進める。
	// 尾を抜けた(帯の幅ぶん行き過ぎた)ものは捨てる。
	//
	// ここが書くのは「どこを光らせるか」だけで、実際に発光を書き換えるのは
	// BoidWaveSystem。受け渡しは WormWaveResource 経由
	//======================================================================================
	void SwarmBossController::UpdateWave(Engine::GameObject::ObjectContext& a_context)
	{
		if (!a_context.pWorld) return;

		const float _dt = a_context.dt;

		// 尾を抜けてから捨てるまでの余裕。
		// 尾ちょうどで消すと、最後の小隊のボイドが光り終わる前に消えてしまう
		const float _endPos = GetWormLength() + m_waveWidth;

		//----------------------------------------------------------------------
		// 走っているものを進める(抜けたものは落とす)
		//
		// 速さは1本ずつが持つ。出すときに今の設定値を写しているので、
		// 走っている最中に速さを変えても、その帯は出たときの速さのまま流れる
		//----------------------------------------------------------------------
		size_t _alive = 0;
		for (Component::SwarmBossWave& _wave : m_waveVec)
		{
			_wave.position += _wave.speed * _dt;
			if (_wave.position > _endPos) continue;

			m_waveVec[_alive] = _wave;
			++_alive;
		}
		m_waveVec.resize(_alive);

		//----------------------------------------------------------------------
		// 周期が来たら頭から新しく出す
		//----------------------------------------------------------------------
		m_waveTimer -= _dt;
		if (m_waveTimer <= 0.0f)
		{
			// 周期が0以下だと毎フレーム出て帯が繋がってしまうので、下限を入れる。
			// 行動から倍率を頼まれていれば、そのぶん間隔を縮める(死亡でどんどん速まる)
			m_waveTimer = std::max(m_waveInterval / m_waveSpeedScale, 0.01f);

			// 上限は超えない。一番古いものから捨てるので、詰まっても新しい帯は必ず出る
			if (m_maxWave > 0)
			{
				if (m_waveVec.size() >= m_maxWave)
				{
					m_waveVec.erase(m_waveVec.begin());
				}

				Component::SwarmBossWave _new = {};
				_new.position = 0.0f;			// 頭から
				_new.speed    = m_waveSpeed * m_waveSpeedScale;
				m_waveVec.push_back(_new);
			}
		}

		//----------------------------------------------------------------------
		// ECS側へ書き写す
		//----------------------------------------------------------------------
		auto& _waveRes = a_context.pWorld->RefResource<WorldResource::WormWaveResource>();

		_waveRes.waves         = m_waveVec;
		_waveRes.width         = m_waveWidth;
		_waveRes.baseIntensity = m_waveBaseIntensity;
		_waveRes.peakIntensity = m_wavePeakIntensity;
		_waveRes.baseColor     = m_waveBaseColor;
		_waveRes.peakColor     = m_wavePeakColor;
		_waveRes.isActive      = true;
	}

	//======================================================================================
	// 頭から尾までの長さ(1次元)
	//--------------------------------------------------------------------------------------
	// 最後尾の小隊長の位置は生成時に決まる(CreatePlatoonLeaders で足し上げた値)。
	// 小隊長が1体も居なければリーダーだけなので0
	//======================================================================================
	float SwarmBossController::GetWormLength() const
	{
		return m_tailAlongWorm;
	}

	//======================================================================================
	// 体当たりのダメージ : 調整値とプレイヤーのカプセルを ECS 側へ書く
	//--------------------------------------------------------------------------------------
	// プレイヤーは1体(操作している機体)。カプセルを持っていなければ、
	// 位置だけの点(半径0)として扱う。見つからなければ何もさせない
	//======================================================================================
	void SwarmBossController::UpdateContactDamage(Engine::GameObject::ObjectContext& a_context)
	{
		if (!a_context.pWorld) return;
		auto& _world = *a_context.pWorld;
		if (!_world.HasResource<WorldResource::SwarmContactDamageResource>()) return;

		auto& _res = _world.RefResource<WorldResource::SwarmContactDamageResource>();
		_res.damage     = m_contactDamage;
		_res.cooldown   = m_contactDamageCooldown;
		_res.boidRadius = m_boidColliderRadius;
		_res.Clear();

		// 操作しているプレイヤー
		Engine::ECS::Entity _player = Engine::ECS::Limits::INVALID_ENTITY;
		_world.ForEach<const Engine::ECS::ActiveTag, const Component::PlayerControlTag>(
			[&](Engine::ECS::Chunk* a_pChunk, uint32_t a_count, const Engine::ECS::ActiveTag*, const Component::PlayerControlTag*)
			{
				if (_player != Engine::ECS::Limits::INVALID_ENTITY || a_count == 0) return;
				_player = a_pChunk->entityData[0];
			}
		);
		if (_player == Engine::ECS::Limits::INVALID_ENTITY) return;
		if (!_world.HasComponent<Component::LocalTransformComponent>(_player)) return;

		// カプセルは縦の線分 + 半径(CapsuleCollisionSystem と同じ組み方)。
		// プレイヤーは親を持たないので、ローカル座標がそのままワールド座標
		Math::Vector3 _center = _world.RefData<Component::LocalTransformComponent>(_player)->pos;
		Math::Vector3 _half   = {};
		float _radius = 0.0f;
		if (_world.HasComponent<Component::CapsuleColliderComponent>(_player))
		{
			const auto* _pCapsule = _world.RefData<Component::CapsuleColliderComponent>(_player);
			_center += Math::Vector3(_pCapsule->offset);
			_half    = Math::Vector3(0.0f, _pCapsule->height * 0.5f, 0.0f);
			_radius  = _pCapsule->radius;
		}

		_res.player         = _player;
		_res.playerSegmentA = _center - _half;
		_res.playerSegmentB = _center + _half;
		_res.playerRadius   = _radius;
		_res.isActive       = true;
	}

	//======================================================================================
	// 潜る / 出るときの大きな砂埃
	//--------------------------------------------------------------------------------------
	// リーダーの地面との関係(SearchGroundSystem が書く)が切り替わった瞬間に、
	// リーダーの真上(真下)の地表へエフェクトプレハブを炊く。
	// 地面が見つからないフレームは切り替わりとして扱わない(レイの届かない高さに居るだけ)
	//======================================================================================
	void SwarmBossController::UpdateBurrowEffect(Engine::GameObject::ObjectContext& a_context)
	{
		if (!a_context.pWorld || !a_context.pServices || !a_context.pServices->pResourceManager) return;
		auto& _world = *a_context.pWorld;
		auto& _rm = *a_context.pServices->pResourceManager;

		m_burrowEffectTimer -= a_context.dt;

		if (!_world.IsAliveEntity(m_leaderEntity)) return;
		if (!_world.HasComponent<Component::SearchGroundComponent>(m_leaderEntity)) return;
		if (!_world.HasComponent<Component::LocalTransformComponent>(m_leaderEntity)) return;

		const Component::SearchGroundComponent _ground = *_world.RefData<Component::SearchGroundComponent>(m_leaderEntity);
		if (!_ground.isFoundGround) return;

		const bool _isUnderGround = _ground.isUnderGround != 0;

		// 最初に見たときは覚えるだけ(出た瞬間に炊かない)
		if (!m_isLeaderGroundKnown)
		{
			m_isLeaderGroundKnown  = true;
			m_wasLeaderUnderGround = _isUnderGround;
			return;
		}

		if (_isUnderGround == m_wasLeaderUnderGround) return;
		m_wasLeaderUnderGround = _isUnderGround;

		// 地表すれすれを泳いでいると切り替わりが続くので、間を空ける
		if (m_burrowEffectTimer > 0.0f) return;
		if (m_burrowEffectGUID == Core::DEFAULT_GUID) return;

		// 初めて炊くときに読み込む(以降は握ったまま)。
		// 中身を読むのにワールドのコンポーネント情報が要るので、同期で読む
		if (!m_burrowEffectRef.IsValid())
		{
			m_burrowEffectRef = _rm.LoadImmediate<Engine::Resource::EffectPrefab>(m_burrowEffectGUID);
		}

		const Math::Vector3 _leaderPos = _world.RefData<Component::LocalTransformComponent>(m_leaderEntity)->pos;
		const Math::Vector3 _pos(_leaderPos.x, _ground.groundHeight, _leaderPos.z);

		if (App::Utility::SpawnEffectPrefab(_world, _rm, m_burrowEffectRef, _pos))
		{
			m_burrowEffectTimer = m_burrowEffectCooldown;
		}
	}

	//======================================================================================
	// 砂埃 : 調整値を ECS 側へ書き写す
	//--------------------------------------------------------------------------------------
	// 小隊長ぶんのレイとエフェクトの生成は BoidGroundEffectSystem。
	// 1フレームに出した数はここで毎フレーム0に戻す(上限を数え直す)
	//======================================================================================
	void SwarmBossController::UpdateGroundEffect(Engine::GameObject::ObjectContext& a_context)
	{
		if (!a_context.pWorld) return;
		if (!a_context.pWorld->HasResource<WorldResource::WormGroundEffectResource>()) return;

		auto& _res = a_context.pWorld->RefResource<WorldResource::WormGroundEffectResource>();

		_res.effectGUID       = m_groundEffectGUID;
		_res.maxHeight        = m_groundEffectMaxHeight;
		_res.maxDepth         = m_groundEffectMaxDepth;
		_res.nearScale        = m_groundEffectNearScale;
		_res.farScale         = m_groundEffectFarScale;
		_res.underScale       = m_groundEffectUnderScale;
		_res.interval         = m_groundEffectInterval;
		_res.scatterRadius    = m_groundEffectScatterRadius;
		_res.scaleJitter      = m_groundEffectScaleJitter;
		_res.maxSpawnPerFrame = m_groundEffectMaxSpawnPerFrame;
		_res.spawnedThisFrame = 0;

		// 炊けるのは、読み込みが済んでいて、出し切って消える単発のものだけ。
		// 出しっぱなしのパーツがあると destroyOnFinish で消えず、毎秒数百体ずつ溜まっていく
		m_isGroundEffectOneShot = false;

		// 既定値のまま置いた直後など、まだ読み込みを始めていなければここで始める
		if (!m_groundEffectRef.IsValid() && m_groundEffectGUID != Core::DEFAULT_GUID &&
			a_context.pServices && a_context.pServices->pResourceManager)
		{
			m_groundEffectRef =
				a_context.pServices->pResourceManager->RequestLoad<Engine::Resource::EffectAsset>(m_groundEffectGUID);
		}

		if (m_groundEffectRef.IsValid() && a_context.pServices && a_context.pServices->pResourceManager)
		{
			if (const auto* _pEffect = a_context.pServices->pResourceManager->Get(m_groundEffectRef))
			{
				m_isGroundEffectOneShot = IsOneShotEffect(*_pEffect);
			}
		}
		_res.isActive = m_isGroundEffectOneShot;
	}
}
