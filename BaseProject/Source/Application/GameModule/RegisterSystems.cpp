#include "GameModule.h"

#include "Engine/ECS/World/World.h"
#include "Application/Systems/Render/ModelFixupSystem.h"
#include "Application/Systems/Entity/GUIDFixupSystem.h"
#include "Application/Systems/Render/ModelReadyGateSystem.h"
#include "Application/Systems/Attachment/AttachmentReadyGateSystem.h"
#include "Application/Systems/Transform/HierarchyLinkSystem.h"
#include "Application/Systems/Camera/PreCore/CameraStartSystem.h"
#include "Application/Systems/Animation/AnimationModelStartSystem.h"
#include "Application/Systems/Physics/RegisterPhysicsBodySystem.h"
#include "Application/Systems/Attachment/AttachmentNodeLinkSystem.h"
#include "Application/Systems/Input/InputMoveSystem.h"
#include "Application/Systems/Movement/RotationSystem.h"
#include "Application/Systems/Movement/LockOnRotationSystem.h"
#include "Application/Systems/Movement/GravitySystem.h"
#include "Application/Systems/Movement/CharacterMovementSystem.h"
#include "Application/Systems/Physics/RayCollisionSystem.h"
#include "Application/Systems/Physics/PositionIntegrationSystem.h"
#include "Application/Systems/Physics/MovementIntegrationSystem.h"
#include "Application/Systems/Camera/TPS/CameraDeadZoneSystem.h"
#include "Application/Systems/Camera/TPS/TPSCameraFollowSystem.h"
#include "Application/Systems/Camera/TPS/TPSCameraCollisionSystem.h"
#include "Application/Systems/Camera/TPS/TPSSystem.h"
#include "Application/Systems/Camera/PostCore/CameraProjUpdateSystem.h"
#include "Application/Systems/Camera/Direction/RadialBlurSpeedSystem.h"
#include "Application/Systems/Camera/Direction/RadialBlurShakeSystem.h"
#include "Application/Systems/Camera/Direction/CameraShakeSystem.h"
#include "Application/Systems/Camera/Direction/SpeedLineSystem.h"
#include "Application/Systems/Camera/PostCore/AimTargetSystem.h"
#include "Application/Systems/Render/ModelFadeSystem.h"
#include "Application/Systems/Transform/CalcMatrixSystem.h"
#include "Application/Systems/Combat/LockOnTargetSystem.h"
#include "Application/Systems/Weapon/MissileSalvoSystem.h"
#include "Application/Systems/Animation/AnimatorSystem.h"
#include "Application/Systems/Animation/AnimatorInputSystem.h"
#include "Application/Systems/Transform/FollowAnimationNodeSystem.h"
#include "Application/Systems/Camera/CameraSubmitSystem.h"
#include "Application/Systems/Render/PointLightSystem.h"
#include "Application/Systems/Render/ApplyEmissiveOverrideSystem.h"
#include "Application/Systems/Render/HitFlashSystem.h"
#include "Application/Systems/Render/ModelDrawSystem.h"
#include "Application/Systems/Render/AnimatedModelDrawSystem.h"
#include "Application/Systems/Animation/AnimationMatrixFreeSystem.h"
#include "Application/Systems/Animation/AnimatorFreeSystem.h"
#include "Application/Systems/Render/RegisterPrevWorldMatSystem.h"
#include "Application/Systems/Animation/AnimatorFixupSystem.h"
#include "Application/Systems/Animation/PlayerIntentSystem.h"
#include "Application/Systems/Movement/RobotBoostSystem.h"
#include "Application/Systems/Movement/ChargeDashSystem.h"
#include "Application/Systems/Effect/EffectFixupSystem.h"
#include "Application/Systems/Effect/EffectUpdateSystem.h"
#include "Application/Systems/Effect/BoosterEffectSystem.h"
#include "Application/Systems/Effect/EffectDrawSystem.h"
#include "Application/Systems/Transform/UpdateHierarchyDepthSystem.h"
#include "Application/Systems/Transform/CommitHierarchyWorldMatrixSystem.h"
#include "Application/Systems/Physics/CapsuleCollisionSystem.h"
#include "Application/Systems/Physics/SphereCollisionSystem.h"
#include "Application/Systems/Physics/BoundaryClampSystem.h"
#include "Application/Systems/Input/InputActionSystem.h"
#include "Application/Systems/Weapon/WeaponLimitSystem.h"
#include "Application/Systems/Weapon/WeaponFireModeSystem.h"
#include "Application/Systems/Weapon/WeaponMuzzleSystem.h"
#include "Application/Systems/Weapon/WeaponProjectileSpawnSystem.h"
#include "Application/Systems/Weapon/MuzzleFlashSystem.h"
#include "Application/Systems/Weapon/WeaponRecoilSystem.h"
#include "Application/Systems/Weapon/WeaponBodyRecoilSystem.h"
#include "Application/Systems/Weapon/MissileFireSystem.h"
#include "Application/Systems/Weapon/MissileLaunchFeedbackSystem.h"
#include "Application/Systems/Physics/CollisionEventClearSystem.h"
#include "Application/Systems/Physics/HitDetectSystem.h"
#include "Application/Systems/Combat/ExplodeOnHitSystem.h"
#include "Application/Systems/Combat/ExplosionDamageSystem.h"
#include "Application/Systems/Entity/LifeTimeSystem.h"
#include "Application/Systems/Attachment/AttachmentDispatchSystem.h"
#include "Application/Systems/Weapon/SelfWeaponTriggerSystem.h"
#include "Application/Systems/Effect/ThrusterEffectSystem.h"
#include "Application/Systems/Attachment/AttachmentSlotLinkSystem.h"
#include "Application/Systems/Physics/SyncPhysicsBodySystem.h"
#include "Application/Systems/Enemy/SearchPlayerSystem.h"
#include "Application/Systems/Movement/FaceTargetSystem.h"
#include "Application/Systems/Enemy/EnemyMoveIntentSystem.h"
#include "Application/Systems/Movement/LookAroundSystem.h"
#include "Application/Systems/Enemy/EnemyMovementSystem.h"
#include "Application/Systems/Enemy/DroneFlightSystem.h"
#include "Application/Systems/Audio/BoostSoundSystem.h"
#include "Application/Systems/Audio/ChargeDashSoundSystem.h"
#include "Application/Systems/Audio/MissileSoundSystem.h"
#include "Application/Systems/Audio/SoundFreeSystem.h"
#include "Application/Systems/Physics/PhysicsBodyFreeSystem.h"
#include "Application/Systems/Weapon/MuzzleStartSystem.h"
#include "Application/Systems/Combat/HitEventClearSystem.h"
#include "Application/Systems/Combat/DeathEventClearSystem.h"
#include "Application/Systems/Enemy/EnemyShootIntentSystem.h"
#include "Application/Systems/Enemy/CloseCombatIntentSystem.h"
#include "Application/Systems/Weapon/HomingSystem.h"
#include "Application/Systems/Weapon/AlignToVelocitySystem.h"
#include "Application/Systems/Audio/AudioListenerSystem.h"
#include "Application/Systems/Combat/HealthFixupSystem.h"
#include "Application/Systems/Combat/HealthSystem.h"
#include "Application/Systems/Character/HPScaleEffectSystem.h"
#include "Application/Systems/Combat/HitDamageEffectSystem.h"
#include "Application/Systems/Combat/DebugKillSystem.h"
#include "Application/Systems/Combat/DeathStateSystem.h"
#include "Application/Systems/Effect/EffectEventSystem.h"
#include "Application/Systems/Combat/ScoreSystem.h"
#include "Application/Systems/Boid/BoidSnapshotSystem.h"
#include "Application/Systems/Boid/BoidSteeringSystem.h"
#include "Application/Systems/Boid/PlatoonAxisSystem.h"
#include "Application/Systems/Boid/PlatoonAimPointSystem.h"
#include "Application/Systems/Boid/FollowLeaderSystem.h"
#include "Application/Systems/Boid/PlatoonFollowSystem.h"
#include "Application/Systems/Boid/SwarmLookSystem.h"
#include "Application/Systems/Boid/SwarmLeaderMoveSystem.h"
#include "Application/Systems/Boid/BoidWaveSystem.h"
#include "Application/Systems/Boid/SearchGroundSystem.h"
#include "Application/Systems/Boid/BoidGroundEffectSystem.h"
#include "Application/Systems/Effect/DebrisEmitterSystem.h"
#include "Application/Systems/Effect/BallisticSystem.h"
#include "Application/Systems/Character/SimpleDeathMotionSystem.h"
#include "Application/Systems/Character/DeathMotionSystem.h"
#include "Application/Systems/Boid/BoidDeathLeaveSystem.h"
#include "Application/Systems/Effect/OneShotEffectSystem.h"
#include "Application/Systems/Boid/BoidContactDamageSystem.h"
#include "Application/Systems/Boid/SwarmMissileSystem.h"
#include "Application/Systems/Boid/SwarmBurstSystem.h"
#include "Application/Systems/Render/GroundEffectSetSystem.h"
#include "Application/Systems/Effect/GroundImpulseEmitSystem.h"
#include "Application/Systems/Effect/GroundDustEmitterSystem.h"
#include "Application/Systems/UI/HUDGatherSystem.h"
#include "Application/Systems/Boid/Spatial/BoidRegisterSpatialSystem.h"
#include "Application/Systems/Boid/Spatial/BoidSpatialSteeringSystem.h"

namespace App::GameModule
{
	namespace
	{
		// 読み込み直後の補正・到着待ち・親子のつなぎ
		void RegisterSetupSystems(Engine::ECS::World& a_world)
		{
			a_world.RegisterSystem<System::ModelFixupSystem>();
			a_world.RegisterSystem<System::GUIDFixupSystem>();
			a_world.RegisterSystem<System::AnimatorFixupSystem>();
			a_world.RegisterSystem<System::EffectFixupSystem>();
			// 現在体力を最大体力で満たす
			a_world.RegisterSystem<System::HealthFixupSystem>();
			// リソースの到着待ちゲート。
			// AwakeTag -> StartTag の遷移より前に走らせる必要があるため、
			// Awake フェーズの先頭付近に置くこと
			a_world.RegisterSystem<System::ModelReadyGateSystem>();
			a_world.RegisterSystem<System::AttachmentSlotLinkSystem>();
			a_world.RegisterSystem<System::HierarchyLinkSystem>();
			// 親モデルの到着待ちゲート。
			// 親IDの解決(HierarchyLinkSystem)より後に走る必要があるため、
			// 必ずこの位置より下に置くこと
			a_world.RegisterSystem<System::AttachmentReadyGateSystem>();
		}

		// 入力と AI の意図(引き金・移動の入力・索敵)と、それに付く音
		void RegisterIntentSystems(Engine::ECS::World& a_world)
		{
			a_world.RegisterSystem<System::PlayerIntentSystem>();
			a_world.RegisterSystem<System::AttachmentDispatchSystem>();
			// 本体が武器を兼ねているキャラ(銃を子に持たない敵など)の引き金を渡す。
			// 武器が子の場合は上の AttachmentDispatchSystem が受け持つ
			a_world.RegisterSystem<System::SelfWeaponTriggerSystem>();
			a_world.RegisterSystem<System::ThrusterEffectSystem>();
			a_world.RegisterSystem<System::BoostSoundSystem>();
			// チャージダッシュの溜めの音(溜めを進める ChargeDashSystem より後ろの PostUpdate で回る)
			a_world.RegisterSystem<System::ChargeDashSoundSystem>();
			// ミサイルのロック音と発射音(ロックと発射の数の増え方だけを見る)
			a_world.RegisterSystem<System::MissileSoundSystem>();
			a_world.RegisterSystem<System::SearchPlayerSystem>();
			// 索敵結果(isFind)を敵の発射入力へ。銃が子なら AttachmentDispatchSystem が配信する
			a_world.RegisterSystem<System::EnemyShootIntentSystem>();
			// 誘導弾の進行方向決め。速度を書くだけなので Physics の積分より前に置く
			a_world.RegisterSystem<System::HomingSystem>();
			// 細長い弾の見た目を進む向きへ合わせる(誘導で曲がった後の速度を読む)
			a_world.RegisterSystem<System::AlignToVelocitySystem>();
			a_world.RegisterSystem<System::EnemyMoveIntentSystem>();
			// 近距離型の敵の撃つ/動くのリズム。
			// EnemyMoveIntentSystem が書いた移動入力を攻撃圏の中だけ上書きするので、
			// 必ずあちらの後ろに置くこと(PatrolComponent を読んで辺は張ってある)
			a_world.RegisterSystem<System::CloseCombatIntentSystem>();
		}

		// 物理・カメラ・アニメーションの始まりと、描画への送り
		void RegisterStartAndSubmitSystems(Engine::ECS::World& a_world)
		{
			// コライダーを物理空間(Jolt)へ登録する(静的も動くものも)
			a_world.RegisterSystem<System::RegisterPhysicsBodySystem>();
			a_world.RegisterSystem<System::CameraStartSystem>();
			a_world.RegisterSystem<System::AnimationModelStartSystem>();
			a_world.RegisterSystem<System::AttachmentNodeLinkSystem>();
			// カメラを GraphicsEngine へ送る : メインカメラ1台(SceneView)と、描画構成を持つカメラ全部(新レンダーグラフ)
			a_world.RegisterSystem<System::CameraSubmitSystem>();
			// 点光源の位置と設定値を LightManager へ送る。
			// GPUバッファへ詰め直されるのは描画フェーズの後なので、この帯で間に合う
			a_world.RegisterSystem<System::PointLightSystem>();
			// 演出側が置いた発光の差し替えを ModelComponent へ写す(描画の直前)
			a_world.RegisterSystem<System::ApplyEmissiveOverrideSystem>();
		}

		// 移動・旋回・アニメーター
		void RegisterMovementSystems(Engine::ECS::World& a_world)
		{
			a_world.RegisterSystem<System::InputMoveSystem>();
			a_world.RegisterSystem<System::GravitySystem>();
			a_world.RegisterSystem<System::RotationSystem>();
			// プレイヤーの旋回は「撃っているか」で進行方向/狙い方向を切り替えるので専用システムが持つ
			a_world.RegisterSystem<System::LockOnRotationSystem>();
			a_world.RegisterSystem<System::FaceTargetSystem>();
			// 見失い探索中の旋回。視認中(FaceTargetSystem)とは条件が排他
			a_world.RegisterSystem<System::LookAroundSystem>();
			// ポーズ処理へ渡す入力(機体の向き・照準・速度・接地など)
			a_world.RegisterSystem<System::AnimatorInputSystem>();
			// アニメーターのインスタンス : ステート遷移・クリップ・レイヤーの合成・ポーズ処理(加算・腰のひねり・構え)
			a_world.RegisterSystem<System::AnimatorSystem>();
			a_world.RegisterSystem<System::PositionIntegrationSystem>();
			a_world.RegisterSystem<System::MovementIntegrationSystem>();
			a_world.RegisterSystem<System::CharacterMovementSystem>();
			a_world.RegisterSystem<System::DroneFlightSystem>();
			a_world.RegisterSystem<System::EnemyMovementSystem>();
		}

		// TPS カメラと画面効果
		void RegisterCameraSystems(Engine::ECS::World& a_world)
		{
			// デッドゾーンを持つカメラのピボットを動かす(そこからカメラの位置を作る TPSCameraFollowSystem の前)
			a_world.RegisterSystem<System::CameraDeadZoneSystem>();
			// 視点角と自機からカメラの向きと位置を作る
			a_world.RegisterSystem<System::TPSCameraFollowSystem>();
			// 作った位置を地形に合わせて直し、フェードの依頼を書く
			a_world.RegisterSystem<System::TPSCameraCollisionSystem>();
			// 速さに合わせて画角を動かす
			a_world.RegisterSystem<System::TPSSystem>();
			// スピードで動く画角(TPSSystem が fovBoost を書く)を射影行列へ反映する。
			// CameraParamComponent を読むので TPSSystem より後に回る
			a_world.RegisterSystem<System::CameraProjUpdateSystem>();
			// スピードに応じたラジアルブラーの強さ。
			// 画角と同じ speed01 を読むので、それを書く TPSCameraFollowSystem より後に回る
			a_world.RegisterSystem<System::RadialBlurSpeedSystem>();
			// ボスの咆哮などで画面のラジアルブラーを震わせる(速度ぶんとは別に持ち、送るときに足す)
			a_world.RegisterSystem<System::RadialBlurShakeSystem>();
			// 撃った反動などでメインカメラを揺らす行列を作る(掛けるのは CameraSubmitSystem)
			a_world.RegisterSystem<System::CameraShakeSystem>();
			// スピードラインの量(カメラのエフェクトの params[0])。
			// 画角・ブラーと同じ speed01 を読むので、それを書く TPSCameraFollowSystem より後に回る
			a_world.RegisterSystem<System::SpeedLineSystem>();
			// カメラ姿勢が確定した後に狙点レイを撃つ(TPSCameraCollisionSystem より後に回る)
			a_world.RegisterSystem<System::AimTargetSystem>();
			// モデルのフェード係数を TPSCameraCollisionSystem の依頼(手前の障害物・カメラに近い自機)へ寄せる。
			// 依頼(TPSCameraState)を読むので TPSCameraCollisionSystem より後に回る
			a_world.RegisterSystem<System::ModelFadeSystem>();
		}

		// 行列・ロックオン・ミサイル・ブースト
		void RegisterLockOnAndBoostSystems(Engine::ECS::World& a_world)
		{
			a_world.RegisterSystem<System::CalcMatrixSystem>();
			// レティクル内の敵集めとロック。ワールド行列を読むので
			// それを書く CalcMatrix / CommitHierarchyWorldMatrix より後ろに回る
			a_world.RegisterSystem<System::LockOnTargetSystem>();
			a_world.RegisterSystem<System::MissileSalvoSystem>();
			// 肩の武器が受けた一斉射の要求を撃ち出す(要求を出すのは上と、人型ボスは HumanoidBossController)
			a_world.RegisterSystem<System::MissileFireSystem>();
			// 撃った1発ごとの発射炎とカメラの揺れ(撃った後に読む)
			a_world.RegisterSystem<System::MissileLaunchFeedbackSystem>();
			a_world.RegisterSystem<System::RobotBoostSystem>();
			// チャージダッシュ。速度を書く仲間(重力・ブースト)より後に登録して、
			// ダッシュ中はこちらの値が最後に残るようにする
			a_world.RegisterSystem<System::ChargeDashSystem>();
		}

		// 描画とエフェクト
		void RegisterDrawSystems(Engine::ECS::World& a_world)
		{
			a_world.RegisterSystem<System::FollowAnimationNodeSystem>();
			a_world.RegisterSystem<System::RayCollisionSystem>();
			// モデルを描画へ積む(ラスタライズと、RayTag を持つものはレイトレのワールドへ)。
			// アニメーションするものはスキニングも一緒に積む
			a_world.RegisterSystem<System::ModelDrawSystem>();
			a_world.RegisterSystem<System::AnimatedModelDrawSystem>();
			// エフェクト : 時間を進めるのは Update、出すのは Draw
			a_world.RegisterSystem<System::EffectUpdateSystem>();
			// ブースターの噴射の置き方と、吹かした瞬間の膨らみをエフェクトへ渡す
			a_world.RegisterSystem<System::BoosterEffectSystem>();
			a_world.RegisterSystem<System::EffectDrawSystem>();
		}

		// 消えたエンティティの持ち物を返す
		void RegisterFreeSystems(Engine::ECS::World& a_world)
		{
			a_world.RegisterSystem<System::AnimationMatrixFreeSystem>();
			a_world.RegisterSystem<System::AnimatorFreeSystem>();
			a_world.RegisterSystem<System::SoundFreeSystem>();
			a_world.RegisterSystem<System::PhysicsBodyFreeSystem>();
		}

		// 親子の行列と当たり判定
		void RegisterHierarchyAndCollisionSystems(Engine::ECS::World& a_world)
		{
			a_world.RegisterSystem<System::RegisterPrevWorldMatSystem>();
			a_world.RegisterSystem<System::UpdateHierarchyDepthSystem>();
			a_world.RegisterSystem<System::CommitHierarchyWorldMatrixSystem>();
			a_world.RegisterSystem<System::CapsuleCollisionSystem>();
			a_world.RegisterSystem<System::SphereCollisionSystem>();
			// プレイヤーを行ける範囲(Boundary)の内側へ挟む。押し出しの後ろ(タスク側の After で決めている)
			a_world.RegisterSystem<System::BoundaryClampSystem>();
		}

		// 武器
		void RegisterWeaponSystems(Engine::ECS::World& a_world)
		{
			a_world.RegisterSystem<System::InputActionSystem>();
			// 手持ちの武器 : 熱と弾倉の進行 → 撃ち方ごとの発射判定(Job) → 銃口の位置と向き → 弾の生成 → 銃口の光
			a_world.RegisterSystem<System::WeaponLimitSystem>();
			a_world.RegisterSystem<System::WeaponFireModeSystem>();
			a_world.RegisterSystem<System::WeaponMuzzleSystem>();
			a_world.RegisterSystem<System::WeaponProjectileSpawnSystem>();
			a_world.RegisterSystem<System::MuzzleFlashSystem>();
			// プレイヤーの武器が撃ったら反動をカメラの揺れへ足す(弾が出たかを見るので弾の生成の後)
			a_world.RegisterSystem<System::WeaponRecoilSystem>();
			// 撃った武器の取り付け口に合わせて、機体のアニメーターの反動のレイヤーを再生させる
			a_world.RegisterSystem<System::WeaponBodyRecoilSystem>();
			// 動くコライダーのボディを今の姿勢へ合わせる
			a_world.RegisterSystem<System::SyncPhysicsBodySystem>();
		}

		// ヒット・体力・死亡・スコア・音
		void RegisterCombatSystems(Engine::ECS::World& a_world)
		{
			a_world.RegisterSystem<System::CollisionEventClearSystem>();
			a_world.RegisterSystem<System::HitEventClearSystem>();
			// 死亡イベントも読み手が複数(エフェクトとスコア)になったので、
			// ヒットと同じく捨てる係を分けてある
			a_world.RegisterSystem<System::DeathEventClearSystem>();
			a_world.RegisterSystem<System::HitDetectSystem>();
			a_world.RegisterSystem<System::ExplodeOnHitSystem>();
			// 爆風を持つ弾が当たったら、範囲に入った体力持ちへヒットを積む(HealthSystem が読む)
			a_world.RegisterSystem<System::ExplosionDamageSystem>();
			// 被弾で体力を削り、尽きたら死亡状態にする(体力持ちは ExplodeOnHit の対象外)
			a_world.RegisterSystem<System::HealthSystem>();
			// 体力の残りに応じて機体から火花・雷・黒煙を出す。HealthSystem の後ろ
			a_world.RegisterSystem<System::HPScaleEffectSystem>();
			// 体力が減ったら画面と HUD を乱す(DamageEffectPass へ送る)。HealthSystem の後ろ
			a_world.RegisterSystem<System::HitDamageEffectSystem>();
			// 体力が減った敵のモデルを一瞬白く光らせる。HealthSystem の後ろ
			a_world.RegisterSystem<System::HitFlashSystem>();
			// デバッグキーで倒すと予約されたものを死亡させる(Development まで。入口が無ければ何もしない)
			a_world.RegisterSystem<System::DebugKillSystem>();
			// 死亡状態のあいだ入力/AIを止め、指定秒たったら解放予約する。
			// 体力を書く HealthSystem との前後は、タスク側の After("HealthSystem") で決めている
			a_world.RegisterSystem<System::DeathStateSystem>();
			// 寿命持ち(弾・エフェクトなど)の共通処理。尽きたら自分で消える
			a_world.RegisterSystem<System::LifeTimeSystem>();
			// 出来事の対応表(EffectEventsComponent)からエフェクトを出す(Fixup も含む)
			a_world.RegisterSystem<System::EffectEventSystem>();
			// 倒した相手ぶんのスコアを足す(死亡を積む側より後ろで回る)
			a_world.RegisterSystem<System::ScoreSystem>();
			// 3Dサウンドの聞き手。鳴らす側より先に登録して、先にリスナーを更新させる
			a_world.RegisterSystem<System::AudioListenerSystem>();
			a_world.RegisterSystem<System::MuzzleStartSystem>();
		}

		// 群れ(ボイド)
		void RegisterBoidSystems(Engine::ECS::World& a_world)
		{
			// 群れの操舵 : 全員の写しを作ってから、チャンクを分けて操舵する
			a_world.RegisterSystem<System::BoidSnapshotSystem>();
			a_world.RegisterSystem<System::BoidSteeringSystem>();
			// 小隊長の狙われる点を群れの中心に近いボイドへ合わせる(プレイヤーのミサイルが追う)
			a_world.RegisterSystem<System::PlatoonAimPointSystem>();
			a_world.RegisterSystem<System::FollowLeaderSystem>();
			// 群れのボスの向き(リーダー/小隊長は進行方向、ボイドは小隊長の向きへ)。
			// 前方を使う PlatoonFollowSystem より前に置く
			a_world.RegisterSystem<System::SwarmLookSystem>();
			// リーダーの移動入力(SwarmBossController が作る)を目標速度へ
			a_world.RegisterSystem<System::SwarmLeaderMoveSystem>();
			// 小隊長を一つ前の相手の後ろへ追従させる(目標速度だけ書く)
			a_world.RegisterSystem<System::PlatoonFollowSystem>();
			// 体を走る発光のウェーブをボイドへ塗る(ウェーブを出すのは SwarmBossController)。
			// 小隊長の軸をまとめてから、ボイドの発光を塗る
			a_world.RegisterSystem<System::PlatoonAxisSystem>();
			a_world.RegisterSystem<System::BoidWaveSystem>();
			// 上下にレイを打って地表の高さと地中に居るかを書く(ワームボスのアッパー攻撃が読む)
			a_world.RegisterSystem<System::SearchGroundSystem>();
			// ワームの体(ボイド)から上下にレイを打ち、地表へ砂埃を炊く(設定は SwarmBossController)
			a_world.RegisterSystem<System::BoidGroundEffectSystem>();

			// 空間分割系
			a_world.RegisterSystem<System::BoidRegisterSpatialSystem>();		// ボイド空間に登録
			a_world.RegisterSystem<System::BoidSpatialSteeringSystem>();		// ボイドの移動ベクトルを求める
		}

		// 砂埃・破片・死亡モーション・単発エフェクト
		void RegisterDeathEffectSystems(Engine::ECS::World& a_world)
		{
			// 地面の近くを速く動く機体から真下へレイを打ち、地表へ砂埃を炊く(ボイドの砂埃と同じ作り)
			a_world.RegisterSystem<System::GroundDustEmitterSystem>();
			// エフェクトプレハブの破片を撒く(破片のハンドルは PostDeserialize で取る)
			a_world.RegisterSystem<System::DebrisEmitterSystem>();
			// 撒かれた破片を放物線で飛ばし、地面で跳ねて止める
			a_world.RegisterSystem<System::BallisticSystem>();
			// 死亡モーション : 死んだら落とし、地面で止めて時間で消す(爆発は単発エフェクトのイベントへ積む)
			a_world.RegisterSystem<System::SimpleDeathMotionSystem>();
			a_world.RegisterSystem<System::DeathMotionSystem>();
			// 死亡モーションへ移るボイドを群れから外す(操舵・追従・ウェーブ・体当たりを外す)
			a_world.RegisterSystem<System::BoidDeathLeaveSystem>();
			// 単発エフェクトのイベントをまとめて出す。積む側より後ろで回るよう、登録は後ろにしておく
			a_world.RegisterSystem<System::OneShotEffectSystem>();
		}

		// ワームボスの攻撃
		void RegisterSwarmAttackSystems(Engine::ECS::World& a_world)
		{
			// ワームの体(ボイド)がプレイヤーに触れたらダメージを積む(減らすのは HealthSystem)
			a_world.RegisterSystem<System::BoidContactDamageSystem>();
			// ワームの体(ボイド)を切り離して自爆ミサイルにする(切り離す小隊長を決めるのはワームボスの巻き付き攻撃)
			a_world.RegisterSystem<System::SwarmMissileSystem>();
			// ワームボスの死亡で爆散したボイドを飛ばし、時間が来たら落とす(爆散させるのは SwarmBossController)
			a_world.RegisterSystem<System::SwarmBurstSystem>();
		}

		// 地面の演出と HUD
		void RegisterGroundAndHUDSystems(Engine::ECS::World& a_world)
		{
			// グラウンドエフェクトを炊く際の基準となるメッシュを登録
			a_world.RegisterSystem<System::GroundEffectSetSystem>();
			// グラウンドフィールドへ衝撃を積む(テスト用)
			a_world.RegisterSystem<System::GroundImpulseEmitSystem>();
			// HUD が読む値を集めて PlayerHUDResource へ置く(HUD はワールドを直接見ない)。
			// 読むだけで、書くのは自分のリソースだけなので、書く側の後ろへ自動で回る
			a_world.RegisterSystem<System::HUDGatherSystem>();
		}
	}

	void RegisterSystems(Engine::ECS::World& a_world)
	{
		// 登録の順番は実行順に効く(フェーズ内で依存の無いものは登録順に並ぶ)ので、
		// 関数の並びと、各関数の中のコメント(「この位置より下」など)は守ること
		RegisterSetupSystems(a_world);
		RegisterIntentSystems(a_world);
		RegisterStartAndSubmitSystems(a_world);
		RegisterMovementSystems(a_world);
		RegisterCameraSystems(a_world);
		RegisterLockOnAndBoostSystems(a_world);
		RegisterDrawSystems(a_world);
		RegisterFreeSystems(a_world);
		RegisterHierarchyAndCollisionSystems(a_world);
		RegisterWeaponSystems(a_world);
		RegisterCombatSystems(a_world);
		RegisterBoidSystems(a_world);
		RegisterDeathEffectSystems(a_world);
		RegisterSwarmAttackSystems(a_world);
		RegisterGroundAndHUDSystems(a_world);
	}
}
