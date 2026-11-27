#include "GameModule.h"

#include "Engine/ECS/World/World.h"
#include "Application/WorldResource/DeathEventResource.h"
#include "Application/WorldResource/WaveAnnounceResource.h"
#include "Application/WorldResource/OneShotEffectEventResource.h"
#include "Engine/ECS/World/HierarchyResource.h"
#include "Application/WorldResource/SingletonEntityResource.h"
#include "Application/WorldResource/HitEventResource.h"
#include "Application/WorldResource/WormWaveResource.h"
#include "Application/WorldResource/BoidSnapshotResource.h"
#include "Application/WorldResource/PlatoonAxisResource.h"
#include "Application/WorldResource/WormGroundEffectResource.h"
#include "Application/WorldResource/SwarmContactDamageResource.h"
#include "Application/WorldResource/SwarmMissileResource.h"
#include "Application/WorldResource/PlayerHUDResource.h"
#include "Application/WorldResource/UINavigationResource.h"
#include "Application/Object/UI/Manager/UIManager.h"
#include "Application/WorldResource/BoundaryResource.h"
#include "Application/WorldResource/RadialBlurShakeResource.h"
#include "Application/WorldResource/CameraShakeResource.h"

#include "Application/WorldResource/Boid/BoidSpatialPartitioning.h"

#include "../../Engine/Graphics/Animation/AnimatorInstance/AnimatorInstance.h"

namespace App::GameModule
{
	void SetupWorldResources(Engine::ECS::World& a_world)
	{
		//-----------------------------------------------------------------------------------------------------
		// インスタンスデータの登録
		//-----------------------------------------------------------------------------------------------------

		// アニメーション用
		a_world.AddResource<Engine::Pool::ItemPool<Engine::Graphics::Animation::AnimatorInstance>>(); // アニメーターインスタンスバッファ


		// シングルトンインスタンスの登録
		a_world.AddResource<WorldResource::SingletonEntityResource>();
		a_world.AddResource<WorldResource::HitEventResource>();
		a_world.AddResource<WorldResource::DeathEventResource>();
		a_world.AddResource<WorldResource::WaveAnnounceResource>();
		a_world.AddResource<WorldResource::WormWaveResource>();
		// 群れの操舵の写しと、小隊長の軸(前段のシステムが作り、Job が読む)
		a_world.AddResource<WorldResource::BoidSnapshotResource>();
		a_world.AddResource<WorldResource::PlatoonAxisResource>();
		// ワームの体が炊く砂埃の設定(SwarmBossController が書き、BoidGroundEffectSystem が読む)
		a_world.AddResource<WorldResource::WormGroundEffectResource>();
		// ワームの体当たりの設定とプレイヤーの形(SwarmBossController が書き、BoidContactDamageSystem が読む)
		a_world.AddResource<WorldResource::SwarmContactDamageResource>();
		// 自爆ミサイルの切り離しの要求と飛び方(巻き付き攻撃が書き、SwarmMissileSystem が読む)
		a_world.AddResource<WorldResource::SwarmMissileResource>();
		// HUD が読む値(HUDGatherSystem が書き、HUD が読む)
		a_world.AddResource<WorldResource::PlayerHUDResource>();
		// UI の項目移動(キー・パッドで選ぶ)の取り合い(書くのも読むのも UI。システムは触らない)
		a_world.AddResource<WorldResource::UINavigationResource>();
		// 画面全体の UI の一覧(UI が Awake で名乗り、Release で外れる)と、当たり判定・Z順・パネルの積み重ね
		a_world.AddResource<Object::UIManager>();
		// 行ける範囲(Boundary オブジェクトが書き、BoundaryClampSystem が読む)
		a_world.AddResource<WorldResource::BoundaryResource>();
		// 画面のラジアルブラーの震え(ボスの咆哮が書き、RadialBlurShakeSystem が読む)
		a_world.AddResource<WorldResource::RadialBlurShakeResource>();
		// メインカメラの揺れ(撃った反動が足し、CameraShakeSystem が減らしながら行列を作る)
		a_world.AddResource<WorldResource::CameraShakeResource>();
		// 単発エフェクトのイベント(SimpleDeathMotionSystem などが積み、OneShotEffectSystem が出す)
		a_world.AddResource<WorldResource::OneShotEffectEventResource>();

		a_world.AddResource<WorldResource::BoidSpatialPartitioning>();

		//-----------------------------------------------------------------------------------------------------
		// 初期化
		//-----------------------------------------------------------------------------------------------------
		a_world.RefResource<Engine::ECS::HierarchyResource>().isDirty = true;

		// 1フレーム分のヒット数はたかが知れているので少なめに確保
		a_world.RefResource<WorldResource::HitEventResource>().Reserve(256);
		a_world.RefResource<WorldResource::DeathEventResource>().Reserve(64);
		a_world.RefResource<WorldResource::OneShotEffectEventResource>().Reserve(64);

		// 同時に走るウェーブは数本(SwarmBossController の Max Wave)
		a_world.RefResource<WorldResource::WormWaveResource>().Reserve(16);
		// 切り離しの要求は1フレームに数件
		a_world.RefResource<WorldResource::SwarmMissileResource>().Reserve(16);

		// ボイド空間構築
		// セルの一辺はボイドの neighborDistance(4m)に合わせる。
		// セルの数は境界(BoidSpatialSteeringSystem の CalcBoundaryForce が ±100m)を覆う分だけ : 52 × 4m = ±104m
		a_world.RefResource<WorldResource::BoidSpatialPartitioning>().Init({ 0,0,0 }, 4.0f, { 52, 52, 52 });
	}
}
