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
// SwarmBossController の生成 : リーダー → 小隊長 → ボイドを出して束ねる
//==========================================================================================
namespace App::Object
{
	using namespace SwarmBossShared;

	namespace
	{
		// 小隊長を並べる向き(リーダーの後ろ)。左手系 +Z 前方なので -Z。
		// 生成直後の LookAngle は既定(Yaw 0 = +Z 前方)なので、その後ろに並ぶ形になる
		const Math::Vector3 PLATOON_LINE_DIR = { 0.0f, 0.0f, -1.0f };

		//----------------------------------------------------------------------
		// 材料のルートにあるコンポーネントを書き換える。持っていなければ足してから渡す
		// (a_func を空にすれば「無ければ足す」だけになる)
		//----------------------------------------------------------------------
		template<typename T, typename TFunc>
		bool EditRootComponent(
			Engine::ECS::World& a_world,
			std::vector<Engine::Resource::PrefabInstanceData>& a_instanceVec,
			TFunc&& a_func)
		{
			if (a_instanceVec.empty()) return false;

			uint8_t* _pBuf = App::Utility::EnsureInstanceComponent(
				a_world, a_instanceVec[0], a_world.GetCompTypeID<T>());
			if (!_pBuf) return false;

			// バイト列の置き場はアライメントが揃っていないので、手元へ写してから触る
			T _comp = {};
			std::memcpy(&_comp, _pBuf, sizeof(T));
			a_func(_comp);
			std::memcpy(_pBuf, &_comp, sizeof(T));
			return true;
		}

		//----------------------------------------------------------------------
		// 操作しているプレイヤーの位置(ワールド)。見つからなければ false
		//----------------------------------------------------------------------
		bool FindPlayerPos(Engine::ECS::World& a_world, Math::Vector3& a_outPos)
		{
			Engine::ECS::Entity _player = Engine::ECS::Limits::INVALID_ENTITY;
			a_world.ForEach<const Engine::ECS::ActiveTag, const Component::PlayerControlTag>(
				[&](Engine::ECS::Chunk* a_pChunk, uint32_t a_count, const Engine::ECS::ActiveTag*, const Component::PlayerControlTag*)
				{
					if (_player != Engine::ECS::Limits::INVALID_ENTITY || a_count == 0) return;
					_player = a_pChunk->entityData[0];
				}
			);
			if (_player == Engine::ECS::Limits::INVALID_ENTITY) return false;
			if (!a_world.HasComponent<Component::LocalTransformComponent>(_player)) return false;

			// プレイヤーは親を持たないので、ローカル座標がそのままワールド座標
			a_outPos = a_world.RefData<Component::LocalTransformComponent>(_player)->pos;
			return true;
		}

		// 無ければ既定値で足すだけ
		template<typename T>
		bool EnsureRootComponent(
			Engine::ECS::World& a_world,
			std::vector<Engine::Resource::PrefabInstanceData>& a_instanceVec)
		{
			return EditRootComponent<T>(a_world, a_instanceVec, [](T&) {});
		}

		//----------------------------------------------------------------------
		// 移動速度を流し込む(加減速は速度から決める)
		//
		// 追従できるかは速さの配分で決まるので、プレハブの値ではなく
		// こちら(群れ全体の持ち主)が決めた値を入れる。
		// 加減速が小さいと最高速に乗る前に目標が変わってしまうので、速さに比例させる
		//----------------------------------------------------------------------
		void ApplyMoveSpeed(
			Engine::ECS::World& a_world,
			std::vector<Engine::Resource::PrefabInstanceData>& a_instanceVec,
			float a_speed)
		{
			EditRootComponent<Component::MovementParamsComponent>(a_world, a_instanceVec,
				[a_speed](Component::MovementParamsComponent& a_comp)
				{
					a_comp.moveSpeed    = a_speed;
					a_comp.acceleration = a_speed * 4.0f;
					a_comp.deceleration = a_speed * 4.0f;
				}
			);
		}

		//----------------------------------------------------------------------
		// プレハブを読み込んで実体を返す。GUIDが未設定なら nullptr
		//
		// ここは「参照して実体化するだけ」の経路。プレハブの中身は一切書き換えない
		// (BuildSpawnInstanceData が受け取るのは BuildInstanceData が作った複製)。
		//----------------------------------------------------------------------
		const Engine::Resource::Prefab* LoadPrefab(
			Engine::GameObject::ObjectContext& a_context,
			const Core::GUID& a_guid,
			Engine::Handle<Engine::Resource::Prefab>& a_inoutRef)
		{
			if (!a_guid.IsValid()) return nullptr;

			auto& _rm = *a_context.pServices->pResourceManager;

			// 生成に使うので実体ができるまで待つ。
			// 同じGUIDならキャッシュから同じハンドルが返る
			a_inoutRef = _rm.LoadImmediate<Engine::Resource::Prefab>(a_guid);

			const auto* _pPrefab = _rm.Get(a_inoutRef);
			if (!_pPrefab) return nullptr;

			// 中身が無いものは読み込みに失敗したものとして扱う。
			// 空のまま実体化すると、コンポーネントを持たないエンティティが
			// シーンに残る(そのまま保存されると余計なものが増える)
			if (_pPrefab->GetSignature().none())
			{
				ENGINE_WARNING("SwarmBossController : プレハブの中身が空です : %s", a_guid.String().c_str());
				return nullptr;
			}

			return _pPrefab;
		}
	}

	//======================================================================================
	// 生成
	//======================================================================================
	bool SwarmBossController::Spawn(Engine::GameObject::ObjectContext& a_context)
	{
		if (m_isSpawned) return true;
		if (!a_context.pWorld || !a_context.pServices || !a_context.pServices->pResourceManager) return false;

		// 体を向ける Yaw。地面から出すときはプレイヤーの方へ向ける
		// (列は向きの真後ろへ埋めるので、飛び出した柱がプレイヤーの側へ少し傾く)
		m_spawnYaw = 0.0f;
		Math::Vector3 _playerPos = {};
		if (m_isEmergeOnSpawn && FindPlayerPos(*a_context.pWorld, _playerPos))
		{
			float _pitch = 0.0f;
			Component::MakeLookAngleFromDir(Math::Vector3(_playerPos.x - m_spawnPos.x, 0.0f, _playerPos.z - m_spawnPos.z), m_spawnYaw, _pitch);
		}

		// リーダーが居なければ何も出さない。
		// 置いた直後(プレハブ未設定)もここを通るので、止めずに警告だけ出す
		if (!CreateLeader(a_context)) return false;

		// リーダーが出た時点で「出し済み」にする。
		// 小隊長やボイドで失敗しても、出したリーダーの上に二重に出さないため
		m_isSpawned = true;

		// 体力の区切りは満タンから数え直す
		m_reorganizeCount  = 0;
		m_bodyDefenseRatio = 1.0f;
		m_isDying          = false;
		m_isBurst          = false;
		m_isBodyCounted    = false;
		m_waveSpeedScale   = 1.0f;
		m_roarWeight       = 0.0f;
		m_spinSpeed        = 0.0f;
		m_spinAngle        = 0.0f;
		m_spinRadiusRatio  = 0.0f;
		m_isSpinWritten    = false;
		m_isFlightSoundFailed = false;
		m_deathLightRequest   = {};
		m_deathLight          = {};
		m_deathLightBurstTime = 0.0f;

		// 地面から出すなら、最初の行動を出現にする(切り替わるのは最初の行動の更新)
		if (m_isEmergeOnSpawn)
		{
			m_stateMachine.ReserveChangeState(ESwarmBossState::Emerge);
		}

		// 小隊長 → 各小隊長のボイド
		return CreatePlatoonLeaders(a_context);
	}

	bool SwarmBossController::CreateLeader(Engine::GameObject::ObjectContext& a_context)
	{
		auto& _world = *a_context.pWorld;

		// リーダー生成
		const auto* _pPrefab = LoadPrefab(a_context, m_leaderPrefabGUID, m_leaderPrefabHandle);
		if (!_pPrefab)
		{
			ENGINE_WARNING("SwarmBossController : リーダー生成用のプレハブが設定されていません");
			return false;
		}

		// プレハブのインスタンス取得(位置はここで入る)。
		// 地面から出すときは、生成位置の真下へ埋めておく
		App::Utility::SpawnParams _params = {};
		_params.pos = m_spawnPos;
		if (m_isEmergeOnSpawn) _params.pos.y -= std::max(m_emergeDepth, 0.0f);

		std::vector<Engine::Resource::PrefabInstanceData> _instanceVec = {};
		if (!App::Utility::BuildSpawnInstanceData(_world, *_pPrefab, _params, _instanceVec))
		{
			ENGINE_ERRLOG(false, "SwarmBossController : リーダー生成用のプレハブの取得に失敗");
			return false;
		}

		// リーダーに必須なコンポーネントを付与 : すでにあればスキップ
		// (LocalTransform は BuildSpawnInstanceData が足している)
		ApplyMoveSpeed(_world, _instanceVec, m_leaderSpeed);
		EnsureRootComponent<Component::DesiredVelocityComponent>(_world, _instanceVec);
		EnsureRootComponent<Component::BoidLeaderComponent>(_world, _instanceVec);

		// 地面との関係(上下にレイを打つのは SearchGroundSystem)。アッパー攻撃で潜る深さに使う
		EnsureRootComponent<Component::SearchGroundComponent>(_world, _instanceVec);

		// 移動入力の受け皿。中身を書くのはこのクラス(UpdateLeaderBrain)
		EnsureRootComponent<Component::MoveIntentComponent>(_world, _instanceVec);

		// どちらを向いているか。進んでいる向きへ寄せるのは SwarmLookSystem、
		// 体の向きにするのは RotationSystem。既定は Yaw 0 = +Z 前方で、
		// 小隊長を並べる向き(PLATOON_LINE_DIR)と揃えてある。
		// 上下も体ごと向かせる(空を泳ぐので、人型のように上体だけでは向かない)
		EditRootComponent<Component::LookAngleComponent>(_world, _instanceVec,
			[this](Component::LookAngleComponent& a_comp)
			{
				a_comp.isApplyPitchToBody = true;

				// 地面から出すときは真上(上限まで)を向いた姿勢から始める
				if (m_isEmergeOnSpawn)
				{
					a_comp.Yaw   = m_spawnYaw;
					a_comp.Pitch = a_comp.maxPitch;
				}
			}
		);

		// リーダー生成
		m_leaderEntity = App::Utility::CreateInstanceNow(_world, _instanceVec);
		if (m_leaderEntity == Engine::ECS::Limits::INVALID_ENTITY)
		{
			ENGINE_ERRLOG(false, "SwarmBossController : リーダーのエンティティを作れませんでした");
			return false;
		}

		return true;
	}

	bool SwarmBossController::CreatePlatoonLeaders(Engine::GameObject::ObjectContext& a_context)
	{
		auto& _world = *a_context.pWorld;

		m_platoonLeaderEntities.clear();
		m_currentBoids = 0;

		if (m_maxPlatoonLeader == 0) return true;

		// プレハブ取得
		const auto* _pPrefab = LoadPrefab(a_context, m_platoonPrefabGUID, m_platoonPrefab);
		if (!_pPrefab)
		{
			ENGINE_WARNING("SwarmBossController : 小隊長生成用のプレハブが設定されていません");
			return false;
		}

		m_platoonLeaderEntities.reserve(m_maxPlatoonLeader);

		// 一列に並べるので、一つ前の相手とその位置を持ち回る
		Engine::ECS::Entity _preLeader = m_leaderEntity;
		Math::Vector3 _prePos = m_spawnPos;
		if (_world.HasComponent<Component::LocalTransformComponent>(m_leaderEntity))
		{
			_prePos = _world.RefData<Component::LocalTransformComponent>(m_leaderEntity)->pos;
		}

		// 並べる向き。地面から出すときはリーダーが向いている向き(ほぼ真上)の真後ろ = 地中へ縦一列。
		// 小隊長は前の相手の真後ろを追うので、同じ向きに並べておけば出した直後に列が動かない
		Math::Vector3 _lineDir = PLATOON_LINE_DIR;
		if (m_isEmergeOnSpawn && _world.HasComponent<Component::LookAngleComponent>(m_leaderEntity))
		{
			_lineDir = -Component::MakeLookForward(*_world.RefData<Component::LookAngleComponent>(m_leaderEntity));
		}

		// ワーム上の1次元位置。頭(リーダー)を0として、間隔を足し上げていく。
		// 体が曲がっても値は変わらない(伸ばした一本の紐の上での距離)
		float _alongWorm = 0.0f;

		// 最大数分小隊長を生成
		for (uint32_t _i = 0; _i < m_maxPlatoonLeader; ++_i)
		{
			// プレハブのインスタンス取得
			std::vector<Engine::Resource::PrefabInstanceData> _instanceVec = {};
			if (!App::Utility::BuildSpawnInstanceData(_world, *_pPrefab, {}, _instanceVec))
			{
				ENGINE_ERRLOG(false, "SwarmBossController : 小隊長生成用のプレハブの取得に失敗");
				return false;
			}

			// 初期化時に一つ前の小隊長のIDをコンポーネントに覚えさせる
			// 初めの小隊長はリーダーのEntityIDを覚えさせる
			// 間隔はプレハブに保存された値を使う
			float _distance = 0.0f;
			EditRootComponent<Component::PlatoonLeaderComponent>(_world, _instanceVec,
				[&](Component::PlatoonLeaderComponent& a_comp)
				{
					a_comp.preLeader    = _preLeader;
					a_comp.platoonIndex = static_cast<int>(_i);
					_distance = a_comp.distance;

					// ワーム上での位置。一つ前の相手の位置に間隔を足したもの。
					// ボイドはこの値を基準に自分の位置を出す(BoidWaveSystem)
					a_comp.distanceAlongWorm = _alongWorm + a_comp.distance;
				});

			// 一つ前の相手の後ろへ間隔ぶん下げて置く
			const Math::Vector3 _pos = _prePos + _lineDir * _distance;
			EditRootComponent<Component::LocalTransformComponent>(_world, _instanceVec,
				[&](Component::LocalTransformComponent& a_comp)
				{
					a_comp.pos     = _pos;
					a_comp.isDirty = true;
				});

			// 小隊長として要るコンポーネントを足す(速さ・命令の受け皿・砂埃・飛行のエフェクト・向き)
			SetupPlatoonInstance(_world, _instanceVec, _i);

			const Engine::ECS::Entity _entity = App::Utility::CreateInstanceNow(_world, _instanceVec);
			if (_entity == Engine::ECS::Limits::INVALID_ENTITY)
			{
				ENGINE_ERRLOG(false, "SwarmBossController : 小隊長のエンティティを作れませんでした");
				return false;
			}

			m_platoonLeaderEntities.push_back(_entity);
			_preLeader  = _entity;
			_prePos     = _pos;
			_alongWorm += _distance;
		}

		// 最後尾の位置 = ワームの長さ。ウェーブを捨てる位置に使う
		m_tailAlongWorm = _alongWorm;

		// ボイド生成 : 小隊長が出揃ってから数を振り分ける
		return CreateAllBoids(a_context);
	}

	bool SwarmBossController::CreateBoids(
		Engine::GameObject::ObjectContext& a_context,
		Engine::ECS::Entity a_platoonLeader,
		int a_platoonIndex,
		uint32_t a_count,
		const Math::Vector3& a_center)
	{
		if (a_count == 0) return true;

		auto& _world = *a_context.pWorld;
		auto& _rm = *a_context.pServices->pResourceManager;

		// 出すボイドの設定は小隊長が持っている
		if (!_world.HasComponent<Component::BoidSpawnerComponent>(a_platoonLeader))
		{
			ENGINE_WARNING("SwarmBossController : 小隊長のプレハブに BoidSpawnerComponent がありません");
			return false;
		}

		const Engine::Resource::Prefab* _pBoidPrefab = nullptr;
		float _radius = 0.0f;
		{
			// この後エンティティを作るとチャンクが動くことがあるので、
			// コンポーネントへのポインタはこのブロックの中だけで使う
			Component::BoidSpawnerComponent* _pSpawner = _world.RefData<Component::BoidSpawnerComponent>(a_platoonLeader);
			if (!_pSpawner->boidPrefabGUID.IsValid())
			{
				ENGINE_WARNING("SwarmBossController : BoidSpawnerComponent のボイドプレハブが設定されていません");
				return false;
			}

			// 参照は小隊長のコンポーネントが持つ(返すのはその解放フック)。
			// 生成したばかりで入っている値は持ち主ではない(プレハブの保存値)ので、必ず1つ取る
			_rm.LoadImmediate(_pSpawner->prefab, _pSpawner->boidPrefabGUID);

			_pBoidPrefab = _rm.Get(_pSpawner->prefab);
			_radius = _pSpawner->spawnRadius;
		}

		if (!_pBoidPrefab)
		{
			ENGINE_ERRLOG(false, "SwarmBossController : ボイド生成用のプレハブの取得に失敗");
			return false;
		}

		// ボイドの共通設定
		//   追従先 : 自分の小隊長(FollowLeaderSystem が目標地点へ流す)
		//   印     : このオブジェクトのGUID + 小隊番号(生存数を数える)
		App::Utility::SpawnParams _params = {};
		_params.followTarget     = a_platoonLeader;
		_params.spawnerGUID      = GetGUID();
		_params.waveIndex        = a_platoonIndex;

		uint32_t _created = 0;
		for (uint32_t _i = 0; _i < a_count; ++_i)
		{
			_params.pos = a_center + RandomInSphere(_radius);

			std::vector<Engine::Resource::PrefabInstanceData> _instanceVec = {};
			if (!App::Utility::BuildSpawnInstanceData(_world, *_pBoidPrefab, _params, _instanceVec)) break;

			// ボイドとして要るコンポーネントを足す(操舵・所属・体力・当たり・発光・向き)
			SetupBoidInstance(_world, _instanceVec, a_platoonLeader);

			if (App::Utility::CreateInstanceNow(_world, _instanceVec) == Engine::ECS::Limits::INVALID_ENTITY) break;
			++_created;
		}

		m_currentBoids += _created;

		if (_created != a_count)
		{
			ENGINE_WARNING("SwarmBossController : ボイドを出し切れませんでした(%u / %u)", _created, a_count);
			return false;
		}
		return true;
	}

	// 小隊長それぞれに、振り分けた数のボイドを出す
	bool SwarmBossController::CreateAllBoids(Engine::GameObject::ObjectContext& a_context)
	{
		auto& _world = *a_context.pWorld;

		bool _isSucceeded = true;
		for (size_t _i = 0; _i < m_platoonLeaderEntities.size(); ++_i)
		{
			const Engine::ECS::Entity _platoon = m_platoonLeaderEntities[_i];

			// 位置は生成時に書き込んだ値をそのまま読む(まだ行列は組まれていない)
			Math::Vector3 _center = m_spawnPos;
			if (_world.HasComponent<Component::LocalTransformComponent>(_platoon))
			{
				_center = _world.RefData<Component::LocalTransformComponent>(_platoon)->pos;
			}

			const uint32_t _count = GetBoidCountForPlatoon(_i, m_platoonLeaderEntities.size());
			if (!CreateBoids(a_context, _platoon, static_cast<int>(_i), _count, _center))
			{
				_isSucceeded = false;
			}
		}

		return _isSucceeded;
	}

	// 小隊長1体のプレハブへ、群れとして要るコンポーネントを足す
	void SwarmBossController::SetupPlatoonInstance(
		Engine::ECS::World& a_world,
		std::vector<Engine::Resource::PrefabInstanceData>& a_instanceVec,
		uint32_t a_index)
	{
		// 必須なコンポーネントを付与 : すでにあればスキップ。
		// 速さはリーダーより速くしておく(同じだと離された分を詰められない)
		ApplyMoveSpeed(a_world, a_instanceVec, m_leaderSpeed * m_platoonSpeedScale);
		EnsureRootComponent<Component::DesiredVelocityComponent>(a_world, a_instanceVec);

		// 胴回りの回転の命令の受け皿(書くのは UpdateBodySpin、読むのは FollowLeaderSystem)
		EnsureRootComponent<Component::PlatoonSpinComponent>(a_world, a_instanceVec);

		// 円陣の命令の受け皿(書くのは UpdateFormation、読むのは PlatoonFollowSystem / SwarmLookSystem)
		EnsureRootComponent<Component::PlatoonFormationComponent>(a_world, a_instanceVec);

		// 狙われる点。プレイヤーのミサイルは小隊長をロックしてここを追う。
		// 群れの中心に近いボイドへ合わせるのは PlatoonAimPointSystem(小隊長はボイドより先に居るため)
		EnsureRootComponent<Component::AimPointComponent>(a_world, a_instanceVec);

		// 地面との関係(飛んでいるかを見る。レイを打つのは SearchGroundSystem)
		EnsureRootComponent<Component::SearchGroundComponent>(a_world, a_instanceVec);

		// 地面の近く・地面の中で砂埃を炊く番を待つ時間(BoidGroundEffectSystem)。
		// ボイド1体ずつではなく小隊長ごとに炊く。
		// 最初の番をばらしておき、全員が同じフレームにレイを打たないようにする
		EditRootComponent<Component::WarmGroundEffectComponent>(a_world, a_instanceVec,
			[this](Component::WarmGroundEffectComponent& a_comp)
			{
				a_comp.timer = Math::Random::Float(0.0f, std::max(m_groundEffectInterval, 0.01f));
			}
		);

		// 飛んでいるときのエフェクト。間引いて付け、再生の入り切りは UpdateFlightEffect
		if (m_flightEffectGUID != Core::DEFAULT_GUID && (a_index % std::max(m_flightEffectStride, 1u)) == 0)
		{
			EditRootComponent<Component::EffectAssetComponent>(a_world, a_instanceVec,
				[this](Component::EffectAssetComponent& a_comp)
				{
					a_comp.effectGUID      = m_flightEffectGUID;
					a_comp.playOnStart     = false;
					a_comp.destroyOnFinish = false;
				}
			);
		}

		// 前の相手の後ろを狙うのに前方が要る(LookAngle から作る)。
		// 上下も体ごと向く(列が潜っても機体の向きが進路と揃う)
		EditRootComponent<Component::LookAngleComponent>(a_world, a_instanceVec,
			[this](Component::LookAngleComponent& a_comp)
			{
				a_comp.isApplyPitchToBody = true;

				// 地面から出すときはリーダーと同じく上を向いた姿勢から
				if (m_isEmergeOnSpawn)
				{
					a_comp.Yaw   = m_spawnYaw;
					a_comp.Pitch = a_comp.maxPitch;
				}
			}
		);
	}

	// ボイド1体のプレハブへ、ボスの体として要るコンポーネントを足す
	void SwarmBossController::SetupBoidInstance(
		Engine::ECS::World& a_world,
		std::vector<Engine::Resource::PrefabInstanceData>& a_instanceVec,
		Engine::ECS::Entity a_platoonLeader)
	{
		// 必須なコンポーネントを付与 : すでにあればスキップ。
		// 速さはリーダー・小隊長より速くしておく(最後尾なので一番速さが要る)。
		// 舵(maxSteeringForce)も速さに比例させないと、最高速に乗る前に曲がれなくなる
		const float _boidSpeed = m_leaderSpeed * m_boidSpeedScale;
		EditRootComponent<Component::BoidSteeringParamsComponent>(a_world, a_instanceVec,
			[&](Component::BoidSteeringParamsComponent& a_comp)
			{
				a_comp.maxSpeed         = _boidSpeed;
				a_comp.maxSteeringForce = _boidSpeed * 4.0f;
			}
		);
		EditRootComponent<Component::BoidMembershipComponent>(a_world, a_instanceVec,
			[&](Component::BoidMembershipComponent& a_comp)
			{
				a_comp.platoonID = a_platoonLeader;
			}
		);
		ApplyMoveSpeed(a_world, a_instanceVec, _boidSpeed);
		EnsureRootComponent<Component::DesiredVelocityComponent>(a_world, a_instanceVec);

		// ボスの体である印。Controller はこれを数えて体力にする
		EnsureRootComponent<Component::SwarmBossBoidTag>(a_world, a_instanceVec);

		// 防御比率(HealthSystem が受けたダメージに掛ける)。小隊長の整理中だけ 0 にする
		EditRootComponent<Component::DefenseRatioComponent>(a_world, a_instanceVec,
			[this](Component::DefenseRatioComponent& a_comp)
			{
				a_comp.ratio = m_bodyDefenseRatio;
			}
		);

		// 体当たりのダメージ(BoidContactDamageSystem)。持つのは待ち時間だけ
		EnsureRootComponent<Component::BoidContactDamageComponent>(a_world, a_instanceVec);

		// 体を走る発光のウェーブ(BoidWaveSystem)。
		// 計算途中の値と発光の差し替えの置き場。発光を ModelComponent へ写すのは
		// ApplyEmissiveOverrideSystem で、差し替えが立つまではプレハブの発光のまま
		EnsureRootComponent<Component::BoidWaveStateComponent>(a_world, a_instanceVec);
		EnsureRootComponent<Component::EmissiveOverrideComponent>(a_world, a_instanceVec);

		// 当たり判定
		EditRootComponent<Component::ColliderComponent>(a_world, a_instanceVec,
			[&](Component::ColliderComponent& a_comp)
			{
				// プレイヤーの攻撃にだけ当たる(当てに来るのは弾の側)。
				// 自分からは当たりに行かず、押し出しもしないので地形はすり抜ける
				a_comp.layer        = Component::ECollisionLayer::Enemy;
				a_comp.collideLayer = Component::ECollisionLayer::None;
				a_comp.isPhysical   = 0;

				// Mesh 以外なので、ボディは描画メッシュのAABBの箱になる。
				// 半径は判定を出す側の SphereColliderComponent が持つ(下)
				a_comp.shapeType = Engine::Physics::EShapeType::Sphere;
			}
		);

		// 判定を出す側(HitDetectSystem)に要る球と、当たった結果の受け皿
		EditRootComponent<Component::SphereColliderComponent>(a_world, a_instanceVec,
			[&](Component::SphereColliderComponent& a_comp)
			{
				a_comp.radius = m_boidColliderRadius;
			}
		);
		EnsureRootComponent<Engine::ECS::CollisionEvent>(a_world, a_instanceVec);

		// 体力 : 落とされた1体ぶんがボスの体力1になる
		EditRootComponent<Component::HealthComponent>(a_world, a_instanceVec,
			[&](Component::HealthComponent& a_comp)
			{
				a_comp.maxHealth    = m_boidHealth;
				a_comp.releaseDelay = m_boidReleaseDelay;
			}
		);

		// 向きは所属している小隊長の向きへ寄せる(SwarmLookSystem)。上下も体ごと向く
		EditRootComponent<Component::LookAngleComponent>(a_world, a_instanceVec,
			[](Component::LookAngleComponent& a_comp)
			{
				a_comp.isApplyPitchToBody = true;
			}
		);
	}

	uint32_t SwarmBossController::GetBoidCountForPlatoon(size_t a_platoonIndex, size_t a_platoonCount) const
	{
		if (a_platoonCount == 0) return 0;

		const uint32_t _base = m_maxBoid / static_cast<uint32_t>(a_platoonCount);
		const uint32_t _rest = m_maxBoid % static_cast<uint32_t>(a_platoonCount);

		// 余りは前の小隊から1体ずつ足す(合計が最大数と一致するように)
		return _base + (a_platoonIndex < _rest ? 1u : 0u);
	}

	//======================================================================================
	// ボスの体力 : 自分が出したボイドの数
	//--------------------------------------------------------------------------------------
	// 印(SwarmBossBoidTag)を数えるだけ。ボイドのIDは持ち歩かないので、撃ち落とされて
	// 消えたぶんは次のフレームの数え上げで自然に減る。
	//
	// ・同じシーンに群れのボスが2体居ても混ざらないよう、生成元の印(SpawnerComponent)も見る。
	// ・死亡状態のものは数えない。体力が尽きてもすぐには消えず(演出の猶予)、
	//   ActiveTag はその間も付いたままなので、ここで外さないと落としたぶんが反映されない。
	//======================================================================================
	uint32_t SwarmBossController::CountAliveBoids(Engine::GameObject::ObjectContext& a_context) const
	{
		uint32_t _count = 0;
		const Core::GUID _self = GetGUID();

		// 解放待ち(ActiveTag が外れたもの)は数えない
		a_context.pWorld->ForEach<const Engine::ECS::ActiveTag, const Component::SwarmBossBoidTag, const Component::SpawnerComponent>(
			[&_count, &_self, &a_context](
				Engine::ECS::Chunk* a_pChunk,
				uint32_t a_count,
				const Engine::ECS::ActiveTag* /*a_activeTagArray*/,
				const Component::SwarmBossBoidTag* /*a_boidTagArray*/,
				const Component::SpawnerComponent* a_spawnerArray)
			{
				for (uint32_t _i = 0; _i < a_count; ++_i)
				{
					if (a_spawnerArray[_i].spawnerGUID != _self) continue;

					// 死亡状態(消えるのを待っているだけ)のものは体力に数えない
					const Engine::ECS::Entity _entity = a_pChunk->entityData[_i];
					if (a_context.pWorld->HasComponent<Component::HealthComponent>(_entity))
					{
						const auto* _pHealth = a_context.pWorld->RefData<Component::HealthComponent>(_entity);
						if (_pHealth && _pHealth->isDead) continue;
					}

					++_count;
				}
			}
		);

		return _count;
	}
}
