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
// SwarmBossController の保存とインスペクター
//==========================================================================================
namespace App::Object
{
	using namespace SwarmBossShared;

	//======================================================================================
	// シリアライズ
	//======================================================================================
	void SwarmBossController::Archive(Engine::Persistence::Archive& a_ar, Engine::GameObject::ObjectContext& a_context)
	{
		// ---- リーダー ----
		a_ar.GUIDField("LeaderPrefabGUID", m_leaderPrefabGUID);
		a_ar.Field("SpawnPos", m_spawnPos);

		// ---- 小隊長 ----
		a_ar.GUIDField("PlatoonPrefabGUID", m_platoonPrefabGUID);
		a_ar.Field("MaxPlatoonLeader", m_maxPlatoonLeader);

		// ---- ボイド ----
		a_ar.Field("MaxBoid", m_maxBoid);
		a_ar.Field("BoidColliderRadius", m_boidColliderRadius);
		a_ar.Field("BoidHealth", m_boidHealth);
		a_ar.Field("BoidReleaseDelay", m_boidReleaseDelay);
		a_ar.Field("ContactDamage", m_contactDamage);
		a_ar.Field("ContactDamageCooldown", m_contactDamageCooldown);

		// ---- 速さの配分 ----
		a_ar.Field("LeaderSpeed", m_leaderSpeed);
		a_ar.Field("PlatoonSpeedScale", m_platoonSpeedScale);
		a_ar.Field("BoidSpeedScale", m_boidSpeedScale);

		// ---- 行動 ----
		// 調整値は各ステートが持つ(保存名は保存済みのシーンと合わせてある)
		m_stateMachine.Archive(a_ar);
		a_ar.Field("ReorganizeHpInterval", m_reorganizeHpInterval);
		a_ar.Field("DeathHp", m_deathHp);
		a_ar.GUIDField("BurstEffectGUID", m_burstEffectGUID);
		a_ar.Field("BurstEffectScale", m_burstEffectScale);
		if (a_ar.IsLoading()) m_burstEffectRef = {};	// GUID が変わっているかもしれないので、死亡に入ったときに読み直す

		// ---- ウェーブ ----
		// 走っている位置は生成後に決まるので保存しない
		a_ar.Field("WaveSpeed", m_waveSpeed);
		a_ar.Field("WaveInterval", m_waveInterval);
		a_ar.Field("WaveWidth", m_waveWidth);
		a_ar.Field("MaxWave", m_maxWave);
		a_ar.Field("WaveBaseIntensity", m_waveBaseIntensity);
		a_ar.Field("WavePeakIntensity", m_wavePeakIntensity);
		a_ar.Field("WaveBaseColor", m_waveBaseColor);
		a_ar.Field("WavePeakColor", m_wavePeakColor);

		// ---- 砂埃 ----
		a_ar.GUIDField("GroundEffectGUID", m_groundEffectGUID);
		a_ar.Field("GroundEffectMaxHeight", m_groundEffectMaxHeight);
		a_ar.Field("GroundEffectMaxDepth", m_groundEffectMaxDepth);
		a_ar.Field("GroundEffectNearScale", m_groundEffectNearScale);
		a_ar.Field("GroundEffectFarScale", m_groundEffectFarScale);
		a_ar.Field("GroundEffectUnderScale", m_groundEffectUnderScale);
		a_ar.Field("GroundEffectInterval", m_groundEffectInterval);
		a_ar.Field("GroundEffectMaxSpawnPerFrame", m_groundEffectMaxSpawnPerFrame);

		// ---- 潜る / 出るときの大きな砂埃 ----
		// 読み込みは初めて炊くとき(UpdateBurrowEffect)。中身を読むのにワールドが要るため
		a_ar.GUIDField("BurrowEffectGUID", m_burrowEffectGUID);
		a_ar.Field("BurrowEffectCooldown", m_burrowEffectCooldown);

		// 炊くたびに読み込みが走らないよう、読んだ時点で握っておく
		if (a_ar.IsLoading() && a_context.pServices && a_context.pServices->pResourceManager)
		{
			m_groundEffectRef = (m_groundEffectGUID != Core::DEFAULT_GUID)
				? a_context.pServices->pResourceManager->RequestLoad<Engine::Resource::EffectAsset>(m_groundEffectGUID)
				: Engine::Handle<Engine::Resource::EffectAsset>{};
		}

		//----------------------------------------------------------------------
		// ここから下は項目ごとに区切りで囲む。足すときは末尾へ新しい区切りで(バイナリは書いた順に読む)
		//----------------------------------------------------------------------
		// ---- 出現と咆哮 ----
		{
			Engine::Persistence::ArchiveSection _section(a_ar, "SwarmBossEmerge");
			a_ar.Field("IsEmergeOnSpawn", m_isEmergeOnSpawn);
			a_ar.Field("EmergeDepth", m_emergeDepth);

			a_ar.GUIDField("RoarSoundGUID", m_roarSoundGUID);
			a_ar.Field("RoarVolume", m_roarVolume);
			a_ar.Field("RoarBlurStrength", m_roarBlurStrength);
			a_ar.Field("RoarBlurStrengthJitter", m_roarBlurStrengthJitter);
			a_ar.Field("RoarBlurCenterJitter", m_roarBlurCenterJitter);
			a_ar.Field("RoarBlurFrequency", m_roarBlurFrequency);
		}

		// ---- 胴回りの回転 ----
		{
			Engine::Persistence::ArchiveSection _section(a_ar, "SwarmBossSpin");
			a_ar.Field("SpinMaxSpeed", m_spinMaxSpeed);
			a_ar.Field("SpinAcceleration", m_spinAcceleration);
			a_ar.Field("SpinDeceleration", m_spinDeceleration);
			a_ar.Field("SpinRadius", m_spinRadius);
			a_ar.Field("SpinRadiusRate", m_spinRadiusRate);
			a_ar.Field("SpinTwist", m_spinTwist);
		}

		// ---- 攻撃の鳴き声と断末魔 ----
		{
			Engine::Persistence::ArchiveSection _section(a_ar, "SwarmBossCry");
			a_ar.GUIDField("AttackCrySoundGUID", m_attackCrySoundGUID);
			a_ar.Field("AttackCryVolume", m_attackCryVolume);
			a_ar.GUIDField("DeathCrySoundGUID", m_deathCrySoundGUID);
			a_ar.Field("DeathCryVolume", m_deathCryVolume);
		}

		// ---- 飛んでいるときのエフェクトと飛行音 ----
		{
			Engine::Persistence::ArchiveSection _section(a_ar, "SwarmBossFlight");
			a_ar.GUIDField("FlightEffectGUID", m_flightEffectGUID);
			a_ar.Field("FlightEffectStride", m_flightEffectStride);
			a_ar.GUIDField("FlightSoundGUID", m_flightSoundGUID);
			a_ar.Field("FlightSoundEmitterCount", m_flightSoundEmitterCount);
			a_ar.Field("FlightSoundVolume", m_flightSoundVolume);
			a_ar.Field("FlightSoundUnderRatio", m_flightSoundUnderRatio);
			a_ar.Field("FlightSoundDistanceScaler", m_flightSoundDistanceScaler);
			a_ar.Field("FlightSoundFadeRate", m_flightSoundFadeRate);
		}

		// ---- 砂埃のばらし方 ----
		{
			Engine::Persistence::ArchiveSection _section(a_ar, "SwarmBossGroundEffect");
			a_ar.Field("GroundEffectScatterRadius", m_groundEffectScatterRadius);
			a_ar.Field("GroundEffectScaleJitter", m_groundEffectScaleJitter);
		}

		// ---- 行動の調整値(ステートごとに区切る) ----
		{
			Engine::Persistence::ArchiveSection _section(a_ar, "SwarmBossStates");
			m_stateMachine.ArchiveAppended(a_ar);
		}

		// ---- フェーズ ----
		{
			Engine::Persistence::ArchiveSection _section(a_ar, "SwarmBossPhases");
			for (size_t _i = 0; _i < m_phases.size(); ++_i)
			{
				m_phases[_i].Archive(a_ar, "Phase" + std::to_string(_i + 1));
			}
		}

		// 鳴き声が差し替わっているかもしれないので、次に鳴くときに借り直す
		if (a_ar.IsLoading())
		{
			ReleaseCrySounds(a_context);
			ReleaseFlightSounds(a_context);
			m_isFlightSoundFailed = false;
		}
	}

	//======================================================================================
	// エディター
	//======================================================================================
	void SwarmBossController::DrawInspector(Engine::GameObject::ObjectContext& a_context)
	{
		if (!a_context.pServices) return;
		auto& _services = *a_context.pServices;

		DrawSpawnInspector(_services);
		DrawHealthInspector(a_context, _services);
		DrawCryInspector(a_context, _services);
		DrawFlightInspector(a_context, _services);
		DrawSpinInspector();
		DrawPhaseInspector();
		DrawWaveInspector(_services);
		DrawRuntimeInspector(a_context);
	}

	// 生成 : リーダー・小隊長・ボイドと速さ
	void SwarmBossController::DrawSpawnInspector(Engine::EngineServices& a_services)
	{
		Engine::EditorField::Header("リーダー");
		Engine::EditorField::AssetField(a_services, "リーダーのプレハブ", Engine::Resource::EAssetType::Prefab, m_leaderPrefabGUID);
		Engine::EditorField::Field("生成位置", m_spawnPos, 0.1f);
		Engine::EditorField::Field("地面から出す", m_isEmergeOnSpawn);
		Engine::EditorField::Tooltip("生成位置の真下へ縦一列に埋めて出し、出現の行動(真上へ飛び出してとぐろを巻き、鳴く)から始める");
		if (m_isEmergeOnSpawn)
		{
			Engine::EditorField::Field("頭を埋める深さ", m_emergeDepth, 0.5f, 0.0f);
			Engine::EditorField::Tooltip("生成位置からの深さ。体はさらにその下へ並ぶ(体の長さぶん)");
		}

		Engine::EditorField::Header("小隊長");
		Engine::EditorField::AssetField(a_services, "小隊長のプレハブ", Engine::Resource::EAssetType::Prefab, m_platoonPrefabGUID);
		Engine::EditorField::Field("小隊長の最大数", m_maxPlatoonLeader);
		Engine::EditorField::Tooltip("リーダーの後ろ(-Z)へ、PlatoonLeaderComponent.distance の間隔で一列に並ぶ");

		Engine::EditorField::Header("ボイド");
		Engine::EditorField::Field("ボイドの最大数", m_maxBoid);
		if (m_maxPlatoonLeader > 0)
		{
			Engine::EditorField::HelpText("1小隊あたり %u 体(先頭から %u 小隊は +1)", m_maxBoid / m_maxPlatoonLeader, m_maxBoid % m_maxPlatoonLeader);
		}
		Engine::EditorField::HelpText("出すボイドのプレハブと広さ : 小隊長プレハブの BoidSpawnerComponent");

		Engine::EditorField::Field("ボイドの判定半径", m_boidColliderRadius, 0.05f, 0.0f);
		Engine::EditorField::Field("ボイドの体力", m_boidHealth, 1.0f, 0.0f);
		Engine::EditorField::Field("ボイドが消えるまでの猶予", m_boidReleaseDelay, 0.05f, 0.0f);
		Engine::EditorField::Tooltip("当たるのはプレイヤーの攻撃だけ(地形はすり抜ける)");

		Engine::EditorField::Field("体当たりのダメージ", m_contactDamage, 0.5f, 0.0f);
		Engine::EditorField::Field("体当たりの待ち時間", m_contactDamageCooldown, 0.05f, 0.0f);
		Engine::EditorField::Tooltip("ボイドごとに、プレイヤーに触れたらダメージを与え、その後この秒数は判定しない");

		Engine::EditorField::Header("速さ");
		Engine::EditorField::Field("リーダーの速さ", m_leaderSpeed, 0.5f, 0.0f);
		Engine::EditorField::Field("小隊長の倍率", m_platoonSpeedScale, 0.05f, 0.0f);
		Engine::EditorField::Field("ボイドの倍率", m_boidSpeedScale, 0.05f, 0.0f);
		Engine::EditorField::Tooltip("小隊長 %.1f / ボイド %.1f (生成時に書き込み、プレハブの値より優先)", m_leaderSpeed * m_platoonSpeedScale, m_leaderSpeed * m_boidSpeedScale);
	}

	// 体力 : 小隊長の整理と死亡
	void SwarmBossController::DrawHealthInspector(Engine::GameObject::ObjectContext& a_context, Engine::EngineServices& a_services)
	{
		Engine::EditorField::Header("小隊長の整理");
		Engine::EditorField::Field("整理する体力の間隔", m_reorganizeHpInterval);
		Engine::EditorField::Tooltip("ボイドがこの数だけ減るたびに球状にまとまり、小隊長を体力の比率まで減らす(0 で整理しない)");
		if (m_reorganizeHpInterval > 0)
		{
			const int _next = static_cast<int>(m_maxBoid) - static_cast<int>(m_reorganizeHpInterval * (m_reorganizeCount + 1));
			Engine::EditorField::HelpText("次 : 体力 %d (整理済み %u 回)", _next, m_reorganizeCount);
		}
		Engine::EditorField::Value("体の防御比率", "%.2f", m_bodyDefenseRatio);

		Engine::EditorField::Header("死亡");
		Engine::EditorField::Field("死亡する体力", m_deathHp);
		Engine::EditorField::Tooltip("体力がこれ以下になったら、地上の高いところで球状にまとまり、ウェーブを速めて爆散する(0 で死亡しない)");
		if (Engine::EditorField::AssetField(a_services, "爆散のエフェクト", Engine::Resource::EAssetType::EffectAsset, m_burstEffectGUID))
		{
			// 差し替えたら読み直す
			m_burstEffectRef = {};
			RequestLoadBurstEffect(a_context);
		}
		if (m_burstEffectGUID == Core::DEFAULT_GUID)
		{
			Engine::EditorField::HelpText("(未設定 : 中心の爆発は出ない)");
		}
		else if (m_burstEffectRef.IsValid())
		{
			// 出しっぱなしのパーツがあると destroyOnFinish で消えずに残り続ける
			const auto* _pEffect = a_services.pResourceManager->Get(m_burstEffectRef);
			if (_pEffect && !IsOneShotEffect(*_pEffect))
			{
				Engine::EditorField::ErrorText("長さ0(終わらない)のパーツがあるため、消えずに残り続ける");
			}
		}
		Engine::EditorField::Field("爆散のエフェクトの大きさ", m_burstEffectScale, 0.1f, 0.0f);
		Engine::EditorField::Value("死亡中", "%s%s", m_isDying ? "はい" : "いいえ", m_isBurst ? " (爆散済み)" : "");
		Engine::EditorField::Value("ウェーブの倍率", "x %.2f", m_waveSpeedScale);
	}

	// 鳴き声と咆哮の画面の震え
	void SwarmBossController::DrawCryInspector(Engine::GameObject::ObjectContext& a_context, Engine::EngineServices& a_services)
	{
		Engine::EditorField::Header("咆哮");
		if (Engine::EditorField::AssetField(a_services, "咆哮(出現)", Engine::Resource::EAssetType::Sound, m_roarSoundGUID))
		{
			// 差し替えたら次に鳴くときに借り直す
			ReleaseCrySounds(a_context);
		}
		Engine::EditorField::Field("咆哮の音量", m_roarVolume, 0.01f, 0.0f);
		if (Engine::EditorField::AssetField(a_services, "攻撃の鳴き声", Engine::Resource::EAssetType::Sound, m_attackCrySoundGUID))
		{
			ReleaseCrySounds(a_context);
		}
		Engine::EditorField::Tooltip("突進・アッパー・ダイブ・巻き付きの始まりに鳴く(画面は震わせない)");
		Engine::EditorField::Field("攻撃の鳴き声の音量", m_attackCryVolume, 0.01f, 0.0f);
		if (Engine::EditorField::AssetField(a_services, "断末魔(死亡)", Engine::Resource::EAssetType::Sound, m_deathCrySoundGUID))
		{
			ReleaseCrySounds(a_context);
		}
		Engine::EditorField::Field("断末魔の音量", m_deathCryVolume, 0.01f, 0.0f);
		Engine::EditorField::HelpText("未設定の鳴き声は鳴らない");
		Engine::EditorField::Line();
		Engine::EditorField::Field("震えの引きずり量", m_roarBlurStrength, 0.005f, 0.0f, 1.0f);
		Engine::EditorField::Tooltip("画面のラジアルブラーへ足す量(UV単位)。カメラのブラーを切っていても掛かる");
		Engine::EditorField::Field("引きずり量の揺れ幅", m_roarBlurStrengthJitter, 0.01f, 0.0f, 1.0f);
		Engine::EditorField::Field("中心の揺れ幅", m_roarBlurCenterJitter, 0.001f, 0.0f, 0.5f);
		Engine::EditorField::Field("揺れの速さ", m_roarBlurFrequency, 0.1f, 0.0f);
		Engine::EditorField::Tooltip("回/秒");
		Engine::EditorField::Value("震えの強さ", "%.2f", m_roarWeight);
		Engine::EditorField::Value("BGM の倍率", "x %.2f%s", m_bgmDuck, m_isBgmDucked ? " (絞り中)" : "");
		if (Engine::EditorField::Button("咆哮を試す")) PlayCry(a_context, ESwarmBossCry::Roar);
		Engine::EditorField::SameLine();
		if (Engine::EditorField::Button("攻撃の鳴き声を試す")) PlayCry(a_context, ESwarmBossCry::Attack);
		Engine::EditorField::SameLine();
		if (Engine::EditorField::Button("断末魔を試す")) PlayCry(a_context, ESwarmBossCry::Death);
	}

	// 飛んでいるときのエフェクトと飛行音
	void SwarmBossController::DrawFlightInspector(Engine::GameObject::ObjectContext& a_context, Engine::EngineServices& a_services)
	{
		Engine::EditorField::Header("飛んでいるときのエフェクトと飛行音");
		Engine::EditorField::AssetField(a_services, "エフェクト", Engine::Resource::EAssetType::EffectAsset, m_flightEffectGUID);
		Engine::EditorField::Tooltip("地上に出ている小隊長から出す、出しっぱなしのエフェクト。生成のときに付けるので、差し替えは次の生成から");
		Engine::EditorField::Field("エフェクトを付ける間隔", m_flightEffectStride);
		Engine::EditorField::Tooltip("何体おきの小隊長に付けるか(1 で全員)。多いほど重い");
		if (Engine::EditorField::AssetField(a_services, "飛行音", Engine::Resource::EAssetType::Sound, m_flightSoundGUID))
		{
			ReleaseFlightSounds(a_context);
			m_isFlightSoundFailed = false;
		}
		Engine::EditorField::Field("飛行音を鳴らす場所の数", m_flightSoundEmitterCount);
		Engine::EditorField::Tooltip("頭から尾へ均等に選んだ小隊長の位置で、ループする音を 3D で鳴らす");
		Engine::EditorField::Field("飛行音の音量", m_flightSoundVolume, 0.01f, 0.0f);
		Engine::EditorField::Field("地中での音量の倍率", m_flightSoundUnderRatio, 0.01f, 0.0f, 1.0f);
		Engine::EditorField::Field("飛行音の届く広さ", m_flightSoundDistanceScaler, 0.5f, 0.01f);
		Engine::EditorField::Tooltip("距離による減衰の倍率。大きいほど遠くまで聞こえる(次に借り直したときから)");
		Engine::EditorField::Field("音量を寄せる速さ", m_flightSoundFadeRate, 0.05f, 0.0f);
		Engine::EditorField::Value("鳴らしている場所", "%u%s", static_cast<uint32_t>(m_flightSoundHandles.size()), m_isFlightSoundFailed ? " (借りられなかった)" : "");
	}

	// 胴回りの回転
	void SwarmBossController::DrawSpinInspector()
	{
		Engine::EditorField::Header("胴回りの回転(突進・ダイブ)");
		Engine::EditorField::Field("回転の最高速", m_spinMaxSpeed, 0.1f, 0.0f);
		Engine::EditorField::Tooltip("ラジアン/秒(6.28 で 1 秒に 1 周)。速すぎるとボイドが追い付けず、輪が崩れる");
		Engine::EditorField::Field("回転を上げる速さ", m_spinAcceleration, 0.1f, 0.0f);
		Engine::EditorField::Tooltip("ラジアン/秒^2。小さいほど、だんだん速くなっていく");
		Engine::EditorField::Field("回転を緩める速さ", m_spinDeceleration, 0.1f, 0.0f);
		Engine::EditorField::Field("輪の半径", m_spinRadius, 0.1f, 0.0f);
		Engine::EditorField::Tooltip("小隊長からの距離(m)。ボイドごとに 0.6〜1 倍へばらける");
		Engine::EditorField::Field("輪を広げる速さ", m_spinRadiusRate, 0.05f, 0.0f);
		Engine::EditorField::Field("小隊長ごとの角度のずれ", m_spinTwist, 0.01f);
		Engine::EditorField::Tooltip("ラジアン。体全体がねじれた螺旋に見える(0 で全員が揃って回る)");
		if (m_spinMaxSpeed > 0.0f && m_spinAcceleration > 0.0f)
		{
			Engine::EditorField::HelpText("最高速まで %.1f 秒(1 秒に %.2f 周)", m_spinMaxSpeed / m_spinAcceleration, m_spinMaxSpeed / DirectX::XM_2PI);
		}
		Engine::EditorField::Value("回転", "%.2f rad/s (頼まれた強さ %.2f / 輪の広がり %.2f)", m_spinSpeed, m_spinRequestRate, m_spinRadiusRatio);
	}

	// フェーズとリーダーの行動
	void SwarmBossController::DrawPhaseInspector()
	{
		Engine::EditorField::Header("フェーズ");
		Engine::EditorField::Value("今のフェーズ", "%s%s", GetPhaseDisplayName(m_phaseIndex),
			m_isPhaseEntryPending ? " (最初の行動を待っている)" : "");
		if (m_phaseIndex + 1 < m_phases.size())
		{
			Engine::EditorField::SameLine();
			if (Engine::EditorField::CreateSmallButton("次へ"))
			{
				// デバッグ : 整理を待たずに進める。最初の行動へ入るのは徘徊に居るとき
				++m_phaseIndex;
				m_isPhaseEntryPending = true;
			}
		}
		for (size_t _i = 0; _i < m_phases.size(); ++_i)
		{
			Engine::EditorField::IDScope _id(static_cast<int>(_i));
			Engine::EditorField::Line();
			Engine::EditorField::HelpText("%s", GetPhaseDisplayName(_i));
			m_phases[_i].DrawInspector();
		}

		Engine::EditorField::Header("リーダーの行動");
		m_stateMachine.DrawInspector();
	}

	// 発光のウェーブと砂埃
	void SwarmBossController::DrawWaveInspector(Engine::EngineServices& a_services)
	{
		Engine::EditorField::Header("ウェーブ");
		Engine::EditorField::Field("ウェーブの速さ", m_waveSpeed, 1.0f, 0.0f);
		Engine::EditorField::Field("ウェーブの間隔", m_waveInterval, 0.05f, 0.0f);
		Engine::EditorField::Field("ウェーブの幅", m_waveWidth, 0.5f, 0.0f);
		Engine::EditorField::Field("ウェーブの最大本数", m_maxWave);
		Engine::EditorField::Field("ベースの発光の強さ", m_waveBaseIntensity, 0.05f, 0.0f);
		Engine::EditorField::Field("ピークの発光の強さ", m_wavePeakIntensity, 0.05f, 0.0f);
		Engine::EditorField::ColorField("ベースの色", m_waveBaseColor);
		Engine::EditorField::ColorField("ピークの色", m_wavePeakColor);
		Engine::EditorField::Tooltip("ブルームは 1.0 を超えた画素を拾うので、ピークはそれより上にする");

		// 頭から尾までを流れるので、1本が抜けるまでにかかる時間を出しておく
		if (m_waveSpeed > 0.0f)
		{
			Engine::EditorField::HelpText("体の長さ %.1f m / 尾まで %.1f 秒(間隔 %.1f 秒)", GetWormLength(), (GetWormLength() + m_waveWidth) / m_waveSpeed, m_waveInterval);
		}
		Engine::EditorField::Value("走っている本数", "%u", static_cast<uint32_t>(m_waveVec.size()));

		Engine::EditorField::Header("砂埃");
		if (Engine::EditorField::AssetField(
			a_services, "砂埃のエフェクト", Engine::Resource::EAssetType::EffectAsset, m_groundEffectGUID))
		{
			m_groundEffectRef = (m_groundEffectGUID != Core::DEFAULT_GUID)
				? a_services.pResourceManager->RequestLoad<Engine::Resource::EffectAsset>(m_groundEffectGUID)
				: Engine::Handle<Engine::Resource::EffectAsset>{};
		}
		if (m_groundEffectGUID == Core::DEFAULT_GUID)
		{
			Engine::EditorField::HelpText("(未設定 : 砂埃は出ない)");
		}
		else if (!m_isGroundEffectOneShot)
		{
			Engine::EditorField::ErrorText("読み込み中か、長さ0(終わらない)のパーツがあるため炊かない");
		}
		Engine::EditorField::Field("炊く高さの上限", m_groundEffectMaxHeight, 0.5f, 0.0f);
		Engine::EditorField::Field("炊く深さの上限", m_groundEffectMaxDepth, 1.0f, 0.0f);
		Engine::EditorField::Field("地表すれすれでの大きさ", m_groundEffectNearScale, 0.01f, 0.0f);
		Engine::EditorField::Field("上限の高さでの大きさ", m_groundEffectFarScale, 0.01f, 0.0f);
		Engine::EditorField::Field("地中での大きさ", m_groundEffectUnderScale, 0.01f, 0.0f);
		Engine::EditorField::Field("炊く間隔", m_groundEffectInterval, 0.05f, 0.01f);
		Engine::EditorField::Tooltip("(小隊長1体が炊く間隔。実際は ±30% ばらす。砂埃が薄れるより長いと体の所々が途切れる)");
		Engine::EditorField::Field("炊く位置のばらし", m_groundEffectScatterRadius, 0.1f, 0.0f);
		Engine::EditorField::Tooltip("(小隊長から水平にこの半径の中へばらす。エフェクトの広さと足して体の太さくらいにすると玉が連ならない)");
		Engine::EditorField::Field("大きさのばらし", m_groundEffectScaleJitter, 0.01f, 0.0f, 0.95f);
		Engine::EditorField::Tooltip("(大きさを ±この割合でばらす)");
		Engine::EditorField::Field("1フレームに出す上限", m_groundEffectMaxSpawnPerFrame);

		Engine::EditorField::Header("潜る/出るときの砂埃(リーダー)");
		if (Engine::EditorField::AssetField(
			a_services, "潜る/出るときのエフェクト", Engine::Resource::EAssetType::EffectPrefab, m_burrowEffectGUID))
		{
			// 差し替えたら次に炊くときに読み直す
			m_burrowEffectRef = {};
		}
		Engine::EditorField::Field("潜る/出るときの砂埃の間隔", m_burrowEffectCooldown, 0.05f, 0.0f);
		Engine::EditorField::Value("リーダーの位置", "%s", !m_isLeaderGroundKnown ? "(不明)"
			: (m_wasLeaderUnderGround ? "地中" : "地上"));

		// 間隔が来たボイドだけがレイを打つので、1フレームの本数の目安を出しておく
		if (m_groundEffectInterval > 0.0f)
		{
			Engine::EditorField::HelpText("レイ : 毎秒およそ %.0f 体(1体につき最大2本)", static_cast<float>(m_maxBoid) / m_groundEffectInterval);
		}
	}

	// 実行中の状態(表示のみ)
	void SwarmBossController::DrawRuntimeInspector(Engine::GameObject::ObjectContext& a_context)
	{
		// ここから下は実行中の状態なので表示のみ
		Engine::EditorField::Header("実行中");
		Engine::EditorField::Value("生成済み", "%s%s", m_isSpawned ? "はい" : "いいえ",
			(!m_isSpawned && m_isHoldAppear) ? " (シーケンスのウェーブ待ち)" : "");
		if (!m_isSpawned)
		{
			// 置いた直後はプレハブ未設定のまま Awake を通っているので、設定してから出せるようにする
			Engine::EditorField::SameLine();
			if (Engine::EditorField::CreateSmallButton("生成"))
			{
				Spawn(a_context);
			}
		}

		Engine::EditorField::Value("リーダー", "%llu", static_cast<unsigned long long>(m_leaderEntity));
		Engine::EditorField::Value("小隊長の数", "%u / %u", static_cast<uint32_t>(m_platoonLeaderEntities.size()), m_maxPlatoonLeader);
		for (size_t _i = 0; _i < m_platoonLeaderEntities.size(); ++_i)
		{
			Engine::EditorField::BulletText("[%u] %llu", static_cast<uint32_t>(_i), static_cast<unsigned long long>(m_platoonLeaderEntities[_i]));
		}
		Engine::EditorField::Value("体力", "%u / %u (生存ボイド数)", m_currentBoids, m_maxBoid);
	}
}
