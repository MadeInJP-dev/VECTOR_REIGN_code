#include "GameModule.h"

#include "Engine/ECS/World/World.h"
#include "Engine/ECS/Components/Lifecycle/PostDeserializeTag.h"
#include "Engine/ECS/Components/Lifecycle/AwakeTag.h"
#include "Engine/ECS/Components/Lifecycle/StartTag.h"
#include "Engine/ECS/Components/Lifecycle/ActiveTag.h"
#include "Application/Components/Render/RayTag.h"
#include "Application/Components/Camera/CameraTag.h"
#include "Application/Components/Input/PlayerControlTag.h"
#include "Application/Components/Camera/CameraParamComponent.h"
#include "Application/Components/Camera/FocusParamComponent.h"
#include "Application/Components/Camera/RadialBlurComponent.h"
#include "Application/Components/Camera/RadialBlurStateComponent.h"
#include "Application/Components/Camera/SpeedLineComponent.h"
#include "Application/Components/Camera/FishEyeComponent.h"
#include "Application/Components/Camera/ProjMatComponent.h"
#include "Application/Components/Camera/FollowTargetComponent.h"
#include "Application/Components/Movement/GravityComponent.h"
#include "Application/Components/Movement/DesiredVelocityComponent.h"
#include "Application/Components/Movement/MovementParamsComponent.h"
#include "Application/Components/Movement/LookAngleComponent.h"
#include "Application/Components/Transform/LocalTransformComponent.h"
#include "Application/Components/Transform/WorldMatrixComponent.h"
#include "Application/Components/Movement/MoveIntentComponent.h"
#include "Application/Components/Physics/ColliderComponent.h"
#include "Application/Components/Physics/RayColliderComponent.h"
#include "Application/Components/Render/ModelComponent.h"
#include "Application/Components/Render/EmissiveOverrideComponent.h"
#include "Application/Components/Render/DynamicRaytracingComponent.h"
#include "Application/Components/Physics/GroundStateComponent.h"
#include "Application/Components/Boid/BoidWaveStateComponent.h"
#include "Application/Components/Animation/AnimatorComponent.h"
#include "Application/Components/Animation/AnimatorInputComponent.h"
#include "Engine/ECS/Components/GUIDComponent.h"
#include "Engine/ECS/Components/TransientTag.h"
#include "Application/Components/Entity/NameComponent.h"
#include "Engine/ECS/Components/HierarchyComponent.h"
#include "Application/Components/Transform/FollowAnimationNodeComponent.h"
#include "Application/Components/Entity/SpawnerComponent.h"
#include "Application/Components/Transform/PreviousWorldMatrixComponent.h"
#include "Application/Components/Movement/BoostParamsComponent.h"
#include "Application/Components/Effect/BoosterEffectComponent.h"
#include "Application/Components/Movement/ChargeDashComponent.h"
#include "Application/Components/Combat/ScoreTargetComponent.h"
#include "Application/Components/Render/PointLightComponent.h"
#include "Application/Components/Attachment/AttachmentSlotsComponent.h"
#include "Application/Components/Camera/TPSCameraStateComponent.h"
#include "Application/Components/Camera/TPSFollowComponent.h"
#include "Application/Components/Physics/SphereColliderComponent.h"
#include "Application/Components/Enemy/EnemyTag.h"
#include "Application/Components/Physics/CapsuleColliderComponent.h"
#include "Application/Components/Combat/ActionIntentComponent.h"
#include "Application/Components/Weapon/WeaponTriggerComponent.h"
#include "Application/Components/Attachment/WeaponMountComponent.h"
#include "Application/Components/Weapon/WeaponFireComponent.h"
#include "Application/Components/Weapon/WeaponConfig/MuzzleComponent.h"
#include "Application/Components/Weapon/WeaponConfig/WeaponRecoilComponent.h"
#include "Application/Components/Weapon/WeaponConfig/BodyRecoilComponent.h"
#include "Application/Components/Weapon/WeaponConfig/AutoFireComponent.h"
#include "Application/Components/Weapon/WeaponConfig/BurstFireComponent.h"
#include "Application/Components/Weapon/WeaponConfig/SemiAutoFireComponent.h"
#include "Application/Components/Weapon/WeaponConfig/WeaponOverHeatComponent.h"
#include "Application/Components/Weapon/WeaponConfig/WeaponAccuracyComponent.h"
#include "Application/Components/Weapon/WeaponConfig/WeaponReloadComponent.h"
#include "Application/Components/Weapon/Hand/WeaponStateComponent.h"
#include "Application/Components/Weapon/Shoulder/MissileStateComponent.h"
#include "Application/Components/Weapon/Shoulder/MissileFireComponent.h"
#include "Engine/ECS/Components/CollisionEvent.h"
#include "Application/Components/Combat/ExplodeOnHitComponent.h"
#include "Application/Components/Combat/ExplosionDamageComponent.h"
#include "Application/Components/Camera/CameraFocusTargetComponent.h"
#include "Application/Components/Camera/CameraFramingComponent.h"
#include "Application/Components/Camera/CameraSpeedResponseComponent.h"
#include "Application/Components/Camera/CameraFovResponseComponent.h"
#include "Application/Components/Camera/CameraCollisionComponent.h"
#include "Application/Components/Combat/AimConfigComponent.h"
#include "Application/Components/Combat/TargetEntityComponent.h"
#include "Application/Components/Combat/LockOnTargetComponent.h"
#include "Application/Components/Combat/AimPointComponent.h"
#include "Application/Components/Enemy/PatrolComponent.h"
#include "Application/Components/Enemy/CloseCombatComponent.h"
#include "Application/Components/Enemy/DroneFlightComponent.h"
#include "Application/Components/Weapon/Projectile/HomingComponent.h"
#include "Application/Components/Weapon/Projectile/AlignToVelocityComponent.h"
#include "Application/Components/Weapon/Projectile/ProjectileComponent.h"
#include "Application/Components/Weapon/Shoulder/MissileLockComponent.h"
#include "Application/Components/Input/ControllerDrivenTag.h"
#include "Application/Components/Boid/BoidSteeringParamsComponent.h"
#include "Application/Components/Boid/BoidLeaderComponent.h"
#include "Application/Components/Boid/PlatoonLeaderComponent.h"
#include "Application/Components/Boid/PlatoonSpinComponent.h"
#include "Application/Components/Boid/PlatoonFormationComponent.h"
#include "Application/Components/Boid/BoidSpawnerComponent.h"
#include "Application/Components/Boid/SwarmBossBoidTag.h"
#include "Application/Components/Boid/SearchGroundComponent.h"
#include "Application/Components/Boid/WarmGroundEffectComponent.h"
#include "Application/Components/Effect/DebrisEmitterComponent.h"
#include "Application/Components/Effect/BallisticComponent.h"
#include "Application/Components/Character/SimpleDeathMotionComponent.h"
#include "Application/Components/Character/DeathMotionComponent.h"
#include "Application/Components/Character/DeathSmokeTag.h"
#include "Application/Components/Boid/BoidContactDamageComponent.h"
#include "Application/Components/Boid/SwarmMissileComponent.h"
#include "Application/Components/Combat/DefenseRatioComponent.h"
#include "Application/Components/Boid/SwarmBurstComponent.h"
#include "Application/Components/Effect/GroundEffectTag.h"
#include "Application/Components/Effect/GroundImpulseEmitterComponent.h"
#include "Application/Components/Effect/GroundDustEmitterComponent.h"
#include "Application/Components/Audio/AudioListenerComponent.h"
#include "Application/Components/Audio/ChargeDashSoundComponent.h"
#include "Application/Components/Audio/MissileLockSoundComponent.h"
#include "Application/Components/Audio/MissileLaunchSoundComponent.h"
#include "Application/Components/Combat/HealthComponent.h"
#include "Application/Components/Render/HitFlashComponent.h"
#include "Application/Components/Character/HPScaleEffectComponent.h"
#include "Application/Components/Combat/HitDamageEffectComponent.h"
#include "Application/Components/Effect/EffectComponent.h"
#include "Application/Components/Effect/EffectAssetComponent.h"
#include "Application/Components/Entity/LifeTimeComponent.h"
#include "Application/Components/Effect/EffectEventsComponent.h"
#include "Engine/Graphics/Raytracing/DynamicRaytracingData.h"
#include "Application/Systems/Weapon/WeaponMuzzleSystem.h"
#include "Application/Components/Boid/Spatial/BoidSpatialComponent.h"
#include "Application/Components/Boid/Spatial/BoidSpatialSteeringParamsComponent.h"

namespace App::GameModule
{
	namespace
	{
		// 印とカメラ
		void RegisterTagAndCameraComponents(Engine::ECS::ComponentMetaRegistry& a_registry)
		{
			a_registry.RegisterType<Component::EnemyTag>("EnemyTag");

			a_registry.RegisterType<Component::RayTag>("RayTag");

			a_registry.RegisterType<Component::CameraTag>("CameraTag");
			a_registry.RegisterType<Component::PlayerControlTag>("PlayerControlTag");

			a_registry.RegisterType<Component::CameraParamComponent>("CameraParamComponent");
			a_registry.RegisterType<Component::ProjMatComponent>("ProjMatComponent");
			a_registry.RegisterType<Component::FocusParamComponent>("FocusParamComponent");
			a_registry.RegisterType<Component::RadialBlurComponent>("RadialBlurComponent");
			a_registry.RegisterType<Component::RadialBlurStateComponent>("RadialBlurStateComponent");
			// 速いときにカメラのまわりを流れる風の筋。量を書くのは SpeedLineSystem
			a_registry.RegisterType<Component::SpeedLineComponent>("SpeedLineComponent");
			a_registry.RegisterType<Component::FishEyeComponent>("FishEyeComponent");
		}

		// 移動・姿勢・当たり・モデル・アニメーター
		void RegisterMovementAndModelComponents(Engine::ECS::ComponentMetaRegistry& a_registry)
		{
			a_registry.RegisterType<Component::FollowTargetComponent>("FollowTargetComponent");
			a_registry.RegisterType<Component::DesiredVelocityComponent>("DesiredVelocityComponent");
			a_registry.RegisterType<Component::GravityComponent>("GravityComponent");
			// 移動の設定(保存)と、加減速を掛けた実速度(設定の必須コンポーネント)
			a_registry.RegisterType<Component::MovementParamsComponent>("MovementParamsComponent");
			a_registry.RegisterType<Component::ActualVelocityComponent>("ActualVelocityComponent");
			a_registry.RegisterType<Component::LookAngleComponent>("LookAngleComponent");
			a_registry.RegisterType<Component::ColliderComponent>("ColliderComponent");
			a_registry.RegisterType<Component::RayColliderComponent>("RayColliderComponent");
			a_registry.RegisterType<Component::LocalTransformComponent>("LocalTransformComponent");
			a_registry.RegisterType<Component::WorldMatrixComponent>("WorldMatrixComponent");
			a_registry.RegisterType<Component::ModelComponent>("ModelComponent");
			a_registry.RegisterType<Component::AnimatorComponent>("AnimatorComponent");
			// 基本レイヤーの上に重ねるアニメーター(アニメーションレイヤリング)
			// 腰から下だけを進行方向へ向ける(戦車のような脚)
			// クリップで組んだポーズの上から決まった構えを足す(ガレージの仁王立ちなど)
			a_registry.RegisterType<Component::AnimatorInputComponent>("AnimatorInputComponent");
			a_registry.RegisterType<Component::NameComponent>("NameComponent");
			// 実行中にプレハブから出したものの印。シーンの保存(BaseScene::Archive)はこれを飛ばす
			a_registry.RegisterType<Engine::ECS::TransientTag>("TransientTag");
			// 出現させた側(SceneSequence)の印。ウェーブの全滅判定に使う
			a_registry.RegisterType<Component::SpawnerComponent>("SpawnerComponent");
			a_registry.RegisterType<Component::FollowAnimationNodeComponent>("FollowAnimationNodeComponent");
			a_registry.RegisterType<Component::MoveIntentComponent>("MoveIntentComponent");
			a_registry.RegisterType<Component::PreviousWorldMatrixComponent>("PreviousWorldMatrixComponent");
			// ブーストの設定(保存)と、入力・状態(設定の必須コンポーネント)
			a_registry.RegisterType<Component::BoostParamsComponent>("BoostParamsComponent");
			a_registry.RegisterType<Component::BoostIntentComponent>("BoostIntentComponent");
			a_registry.RegisterType<Component::BoostStateComponent>("BoostStateComponent");
			a_registry.RegisterType<Component::AttachmentSlotsComponent>("AttachmentSlotsComponent");
			a_registry.RegisterType<Component::TPSCameraStateComponent>("TPSCameraStateComponent");
			a_registry.RegisterType<Component::TPSFollowComponent>("TPSFollowComponent");
			a_registry.RegisterType<Component::CapsuleColliderComponent>("CapsuleColliderComponent");
			a_registry.RegisterType<Component::SphereColliderComponent>("SphereColliderComponent");
			a_registry.RegisterType<Component::ActionIntentComponent>("ActionIntentComponent");
		}

		// 武器(Components/Weapon)と当たったときの処理
		void RegisterWeaponComponents(Engine::ECS::ComponentMetaRegistry& a_registry)
		{
			// 武器が外から受け取る引き金。持ち主の命令と武器の挙動を分ける受け口
			a_registry.RegisterType<Component::WeaponTriggerComponent>("WeaponTriggerComponent");
			// このフレームの発射の結果(撃ち方の必須コンポーネント)
			a_registry.RegisterType<Component::WeaponFireComponent>("WeaponFireComponent");
			// 部品(WeaponConfig) : 銃口・撃ち方・熱・弾倉。手持ちにも肩にも付けられる
			a_registry.RegisterType<Component::MuzzleComponent>("MuzzleComponent");
			// 撃ったときのカメラへの反動。撃ち方のコンポーネントの必須。揺らすのは WeaponRecoilSystem → CameraShakeSystem
			a_registry.RegisterType<Component::WeaponRecoilComponent>("WeaponRecoilComponent");
			// 撃ったときの機体の腕・肩の反動の強さ。撃ち方と肩の武器の必須。揺らすのは WeaponBodyRecoilSystem → アニメーターの反動のレイヤー
			a_registry.RegisterType<Component::BodyRecoilComponent>("BodyRecoilComponent");
			a_registry.RegisterType<Component::AutoFireComponent>("AutoFireComponent");
			a_registry.RegisterType<Component::BurstFireComponent>("BurstFireComponent");
			a_registry.RegisterType<Component::SemiAutoFireComponent>("SemiAutoFireComponent");
			a_registry.RegisterType<Component::WeaponOverHeatComponent>("WeaponOverHeatComponent");
			a_registry.RegisterType<Component::WeaponAccuracyComponent>("WeaponAccuracyComponent");
			a_registry.RegisterType<Component::WeaponReloadComponent>("WeaponReloadComponent");
			// 手に持つ武器(Hand) : 何を・どれくらいの速さと威力で撃つか
			a_registry.RegisterType<Component::WeaponStateComponent>("WeaponStateComponent");
			// 肩の武器(Shoulder) : ミサイルのカタログと一斉射
			a_registry.RegisterType<Component::MissileStateComponent>("MissileStateComponent");
			a_registry.RegisterType<Component::MissileFireComponent>("MissileFireComponent");
			// 機体の武器の取り付け口。出撃構成の武器を PlayerSpawner がここへ付ける
			a_registry.RegisterType<Component::WeaponMountComponent>("WeaponMountComponent");
			a_registry.RegisterType<Engine::ECS::CollisionEvent>("CollisionEvent");
			a_registry.RegisterType<Component::ExplodeOnHitComponent>("ExplodeOnHitComponent");
			// 当たったときの範囲ダメージ(ミサイル)。直撃のダメージの代わり
			a_registry.RegisterType<Component::ExplosionDamageComponent>("ExplosionDamageComponent");
		}

		// カメラの追従・狙い・敵の動き・ロックオン
		void RegisterCameraAimAndAIComponents(Engine::ECS::ComponentMetaRegistry& a_registry)
		{
			a_registry.RegisterType<Component::CameraFocusTargetComponent>("CameraFocusTargetComponent");
			// TPSカメラの追従範囲。枠から出たぶんだけカメラを平行移動させる
			a_registry.RegisterType<Component::CameraFramingComponent>("CameraFramingComponent");
			a_registry.RegisterType<Component::CameraSpeedResponseComponent>("CameraSpeedResponseComponent");
			a_registry.RegisterType<Component::CameraFovResponseComponent>("CameraFovResponseComponent");
			// 狙点のレイの設定(保存)と、その結果(設定の必須コンポーネント)
			a_registry.RegisterType<Component::AimConfigComponent>("AimConfigComponent");
			a_registry.RegisterType<Component::AimResultComponent>("AimResultComponent");
			// 近距離型の敵の「足を止めて撃つ / 撃たずに動き直す」のリズム
			a_registry.RegisterType<Component::CloseCombatComponent>("CloseCombatComponent");
			a_registry.RegisterType<Component::PatrolComponent>("PatrolComponent");
			a_registry.RegisterType<Component::DroneFlightComponent>("DroneFlightComponent");
			a_registry.RegisterType<Component::TargetEntityComponent>("TargetEntityComponent");
			// プレイヤーのレティクル内の敵とロック対象。HUDと旋回が読む
			a_registry.RegisterType<Component::LockOnTargetComponent>("LockOnTargetComponent");
			a_registry.RegisterType<Component::AimPointComponent>("AimPointComponent");
			// ミサイルの溜め(持ち主側)。コンバットレティクル内の敵を溜めて、肩の武器へ一斉射を要求する
			a_registry.RegisterType<Component::MissileLockComponent>("MissileLockComponent");
			// 入力を作るのがシーンの持ち主のオブジェクト(HumanoidBossController など)である印。付けるのは出した持ち主
			a_registry.RegisterType<Component::ControllerDrivenTag>("ControllerDrivenTag");
		}

		// 音・体力・エフェクト・弾
		void RegisterSoundHealthAndEffectComponents(Engine::ECS::ComponentMetaRegistry& a_registry)
		{
			a_registry.RegisterType<Component::AudioListenerComponent>("AudioListenerComponent");
			a_registry.RegisterType<Component::ChargeDashSoundComponent>("ChargeDashSoundComponent");
			a_registry.RegisterType<Component::MissileLockSoundComponent>("MissileLockSoundComponent");
			a_registry.RegisterType<Component::MissileLaunchSoundComponent>("MissileLaunchSoundComponent");
			a_registry.RegisterType<Component::HealthComponent>("HealthComponent");
			// 被弾で一瞬光らせる設定。体力の必須。光らせるのは HitFlashSystem
			a_registry.RegisterType<Component::HitFlashComponent>("HitFlashComponent");
			// 体力の残りに応じて機体から火花・雷・黒煙を出す。動かすのは HPScaleEffectSystem
			a_registry.RegisterType<Component::HPScaleEffectComponent>("HPScaleEffectComponent");
			a_registry.RegisterType<Component::HPScaleSmokeTrailTag>("HPScaleSmokeTrailTag");
			// 被弾したときの画面効果(DamageEffectPass)の設定。動かして送るのは HitDamageEffectSystem
			a_registry.RegisterType<Component::HitDamageEffectComponent>("HitDamageEffectComponent");
			a_registry.RegisterType<Component::EffectComponent>("EffectComponent");
			// パーティクル+メッシュをまとめた EffectAsset を再生する
			a_registry.RegisterType<Component::EffectAssetComponent>("EffectAssetComponent");
			// エフェクトの実行中の値(EffectAssetComponent の必須コンポーネント)
			a_registry.RegisterType<Component::EffectRuntimeComponent>("EffectRuntimeComponent");
			a_registry.RegisterType<Component::EffectPlayRequestComponent>("EffectPlayRequestComponent");
			a_registry.RegisterType<Component::EffectOverrideComponent>("EffectOverrideComponent");
			a_registry.RegisterType<Component::LifeTimeComponent>("LifeTimeComponent");
			a_registry.RegisterType<Component::HomingComponent>("HomingComponent");
			a_registry.RegisterType<Component::AlignToVelocityComponent>("AlignToVelocityComponent");
			a_registry.RegisterType<Component::ProjectileComponent>("ProjectileComponent");
		}

		// ブーストの見た目・チャージダッシュ・スコア・点光源
		void RegisterBoostAndLightComponents(Engine::ECS::ComponentMetaRegistry& a_registry)
		{
			a_registry.RegisterType<Component::BoosterEffectComponent>("BoosterEffectComponent");
			// ジャンプ長押しで溜めて直進するチャージダッシュ
			a_registry.RegisterType<Component::ChargeDashComponent>("ChargeDashComponent");
			// 倒す相手であることの印と、倒したときに入るスコア
			a_registry.RegisterType<Component::ScoreTargetComponent>("ScoreTargetComponent");
			// エンティティの位置を光源にする点光源。実体は LightManager のプールにある
			a_registry.RegisterType<Component::PointLightComponent>("PointLightComponent");
		}

		// 群れ(ボイド)とワームボス
		void RegisterSwarmComponents(Engine::ECS::ComponentMetaRegistry& a_registry)
		{
			// 群れの操舵の設定(保存)と、実行中の所属・目標地点(操舵の設定の必須コンポーネント)
			a_registry.RegisterType<Component::BoidSteeringParamsComponent>("BoidSteeringParamsComponent");
			a_registry.RegisterType<Component::BoidMembershipComponent>("BoidMembershipComponent");
			a_registry.RegisterType<Component::BoidTargetComponent>("BoidTargetComponent");
			// 群れのボスの先頭(SwarmBossController が指示を出す相手)の印
			a_registry.RegisterType<Component::BoidLeaderComponent>("BoidLeaderComponent");
			// リーダーに連なる小隊長。一つ前の相手は SwarmBossController が生成時に書き込む
			a_registry.RegisterType<Component::PlatoonLeaderComponent>("PlatoonLeaderComponent");
			a_registry.RegisterType<Component::PlatoonSpinComponent>("PlatoonSpinComponent");
			// 小隊長への「円陣の置き場所へ行け」という命令(書くのは SwarmBossController)
			a_registry.RegisterType<Component::PlatoonFormationComponent>("PlatoonFormationComponent");
			// 自分の周りに出すボイドの設定(数は出す側が決める)
			a_registry.RegisterType<Component::BoidSpawnerComponent>("BoidSpawnerComponent");
			// 群れのボスの体を作っているボイドの印。数がそのままボスの体力
			a_registry.RegisterType<Component::SwarmBossBoidTag>("SwarmBossBoidTag");
			// 上下にレイを打って地面との関係を持つ(今はワームボスのリーダーが使う)
			a_registry.RegisterType<Component::SearchGroundComponent>("SearchGroundComponent");
			// ワームの体(ボイド)が砂埃を炊く番を待つ時間。付けるのは SwarmBossController
			a_registry.RegisterType<Component::WarmGroundEffectComponent>("WarmGroundEffectComponent");
			
			// 空間分割系
			a_registry.RegisterType<Component::BoidSpatialComponent>("BoidSpatialComponent");
			a_registry.RegisterType<Component::BoidSpatialSteeringParamsComponent>("BoidSpatialSteeringParamsComponent");
		}

		// 破片・死亡モーション・地面の演出ほか
		void RegisterDeathAndGroundComponents(Engine::ECS::ComponentMetaRegistry& a_registry)
		{
			// エフェクトプレハブ : 破片を撒く / 撒かれた破片を放物線で飛ばして着地させる
			a_registry.RegisterType<Component::DebrisEmitterComponent>("DebrisEmitterComponent");
			a_registry.RegisterType<Component::BallisticComponent>("BallisticComponent");
			// 死んだら爆発 → 黒くなって回りながら落下 → 地面で爆発 / 落下中の煙の印(SimpleDeathMotionSystem が付ける)
			a_registry.RegisterType<Component::SimpleDeathMotionComponent>("SimpleDeathMotionComponent");
			a_registry.RegisterType<Component::DeathSmokeTag>("DeathSmokeTag");
			// 死んだらモデルを消し、部位のプレハブの子をばらばらに吹き飛ばす(プレイヤー)
			a_registry.RegisterType<Component::DeathMotionComponent>("DeathMotionComponent");
			// ワームの体(ボイド)の体当たり。持つのは次に判定するまでの待ち時間だけ
			a_registry.RegisterType<Component::BoidContactDamageComponent>("BoidContactDamageComponent");
			// 足元の接地判定。書くのは RayCollisionSystem
			a_registry.RegisterType<Component::GroundStateComponent>("GroundStateComponent");
			// ボイドの発光ウェーブの計算途中の値
			a_registry.RegisterType<Component::BoidWaveStateComponent>("BoidWaveStateComponent");
			// 実行中の発光の差し替え。ModelComponent へ写すのは ApplyEmissiveOverrideSystem
			a_registry.RegisterType<Component::EmissiveOverrideComponent>("EmissiveOverrideComponent");
			// アニメーションするモデルのレイトレ用インスタンス
			a_registry.RegisterType<Component::DynamicRaytracingComponent>("DynamicRaytracingComponent");
			// ワームの体から切り離された自爆ミサイル。付けるのは SwarmMissileSystem
			a_registry.RegisterType<Component::SwarmMissileComponent>("SwarmMissileComponent");
			// 受けたダメージに掛ける比率(0 で無敵)。掛けるのは HealthSystem
			a_registry.RegisterType<Component::DefenseRatioComponent>("DefenseRatioComponent");
			// ワームボスの死亡で爆散して飛び散っているボイド。付けるのは SwarmBossController
			a_registry.RegisterType<Component::SwarmBurstComponent>("SwarmBurstComponent");
			// グラウンドエフェクト用タグ
			a_registry.RegisterType<Component::GroundEffectTag>("GroundEffectTag");
			// グラウンドフィールドへ衝撃を出す(テスト用)。出すのは GroundImpulseEmitSystem
			a_registry.RegisterType<Component::GroundImpulseEmitterComponent>("GroundImpulseEmitterComponent");
			// 地面の近くを速く動く機体が地表へ炊く砂埃。炊くのは GroundDustEmitterSystem
			a_registry.RegisterType<Component::GroundDustEmitterComponent>("GroundDustEmitterComponent");
			// 出来事(生まれた・死んだ・攻撃を受けた)→ エフェクトの対応表。出すのは EffectEventSystem
			a_registry.RegisterType<Component::EffectEventsComponent>("EffectEventsComponent");
			// TPSカメラの地形との判定(障害物の押し出し・地面へのめり込み)。付けなければ TPSCameraCollisionSystem は既定値で判定する
			a_registry.RegisterType<Component::CameraCollisionComponent>("CameraCollisionComponent");
		}
	}

	void RegisterComponents(Engine::ECS::ComponentMetaRegistry& a_registry)
	{
		// ECSにコンポーネントを登録(ライフサイクルのタグ・GUID・親子は ECSEngine が登録済み)。
		// 登録の順番は実行中のタイプIDにだけ効く(保存は名前で行う)ので、足す場所は分野で選んでよい
		RegisterTagAndCameraComponents(a_registry);
		RegisterMovementAndModelComponents(a_registry);
		RegisterWeaponComponents(a_registry);
		RegisterCameraAimAndAIComponents(a_registry);
		RegisterSoundHealthAndEffectComponents(a_registry);
		RegisterBoostAndLightComponents(a_registry);
		RegisterSwarmComponents(a_registry);
		RegisterDeathAndGroundComponents(a_registry);
	}
}
