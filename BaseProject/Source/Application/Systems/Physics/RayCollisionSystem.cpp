#include "RayCollisionSystem.h"

#include "Engine/ECS/World/World.h"

#include "Application/Components/Physics/ColliderComponent.h"
#include "Application/Components/Physics/RayColliderComponent.h"
#include "Application/Components/Transform/LocalTransformComponent.h"
#include "Application/Components/Movement/DesiredVelocityComponent.h"
#include "Application/Components/Physics/GroundStateComponent.h"

#include "Engine/MainEngine.h"
#include "Engine/Physics/PhysicsWorld.h"
#include "Engine/Graphics/DebugDraw/DebugDraw.h"
#include "Engine/Common/Color.h"


namespace App::System
{
	//==========================================================================================
	// RayCollisionSystem
	//
	// 足元へレイを1本撃って地面へスナップさせ、接地判定を GroundStateComponent へ書く。
	//
	// ・GroundStateComponent はプレハブに入れなくてよい。RayColliderComponent を持つものへ
	//   Start フェーズで自動で足す(下の GroundStateAttachSystem)。
	//   Start の時点ではまだ ActiveTag が付いていないので、足しても初期化のやり直しにはならない。
	// ・以前は接地判定を StateMachineComponent::isGround に書いていた。
	//   ステートマシンの書き手が増えると読みたいだけの側の宣言がぶつかるので、分けてある。
	//==========================================================================================
	namespace
	{
		/// <summary>
		/// 足元へレイを撃って地面へスナップさせ、接地を判定する
		/// </summary>
		void RunRayCollision(
			Engine::ECS::Chunk* a_pChunk,
			uint32_t a_count,
			const Engine::ECS::SystemContext& a_ctx,
			std::span<const Component::ColliderComponent> /*a_collArray*/,
			std::span<const Component::RayColliderComponent> a_rayArray,
			std::span<Component::LocalTransformComponent> a_transArray,
			std::span<Component::DesiredVelocityComponent> a_velArray,
			std::span<Component::GroundStateComponent> a_groundArray)
		{
			ENGINE_PROFILE_SCOPE("Physics_GroundRay");
			const auto& _physicsWorld = a_ctx.pWorld->GetResource<Engine::Physics::PhysicsWorld>();

			for (size_t _i = 0; _i < a_count; ++_i)
			{
				Component::LocalTransformComponent& _trans = a_transArray[_i];
				Component::DesiredVelocityComponent& _vel = a_velArray[_i];
				Component::GroundStateComponent& _ground = a_groundArray[_i];
				const Component::RayColliderComponent& _ray = a_rayArray[_i];

				// 足元原点。「段差許容分だけ上」を発射点にして真下へ1本撃つ。
				// カバー範囲 : [足元 - snapDown, 足元 + stepUp]
				Math::Ray _info;
				_info.origin = _trans.pos;
				_info.origin.y += _ray.stepUp;					// 段差分だけ上げる（浮かしも兼ねる）
				_info.direction = { 0.0f, -1.0f, 0.0f };
				_info.maxDistance = _ray.stepUp + _ray.snapDown;	// 上下をまとめて1本

				// 下降中は、このフレームに通ってきた区間にも地面が無かったか調べる。
				// 上のレイが届くのは足元の前後だけなので、1フレームの移動がそれを超えると
				// (ブーストの急降下など)足元がレイの届かない地面の下まで抜ける。
				// 敵や弾の上へ吸い付かないよう、見るのは地面(StaticObject)だけ
				Engine::Physics::RayHit _hit = {};
				bool _isHit = false;

				const float _descent = -_vel.value.y * a_ctx.dt;
				if (_descent > 0.0f)
				{
					Math::Ray _sweep = _info;
					_sweep.origin.y += _descent;
					_sweep.maxDistance = _descent;

					_isHit = _physicsWorld.CastRay(
						_sweep, static_cast<uint32_t>(Component::ECollisionLayer::StaticObject), a_pChunk->entityData[_i], _hit);
				}

				// 静的・動くもの(敵・弾・ボイド)のどれにも当たる。自分自身は除く
				if (!_isHit)
				{
					_isHit = _physicsWorld.CastRay(
						_info, Engine::Physics::QUERY_ALL_LAYERS, a_pChunk->entityData[_i], _hit);
				}

				// プローブのデバッグ表示（緑=接地, 赤=空中。終点に球）
				a_ctx.pServices->pDebugDraw->DrawRay(
					_info.origin, _info.direction, _info.maxDistance, _isHit,
					_isHit ? Engine::Color::GREEN : Engine::Color::RED);

				// 範囲内に地面が無い → 空中
				if (!_isHit)
				{
					_ground.isGround = false;
					continue;
				}

				// ジャンプ上昇中はスナップしない（頭上の段差に吸い付かないように）
				if (_vel.value.y > 0.0f)
				{
					_ground.isGround = false;
					continue;
				}

				// 足元を地面へスナップ（段差登り／下り吸着 の両方をこれ1つで表現）
				_trans.pos.y = _hit.position.y;
				_trans.isDirty = true;
				_vel.value.y = 0.0f;
				_ground.isGround = true;
			}
		}
	}

	void RayCollisionSystem::Init(Engine::ECS::World& a_world)
	{
		//--------------------------------------------------------------------------
		// 接地判定の置き場を付ける(持っていないものだけ)
		//--------------------------------------------------------------------------
		a_world.StartTask<const Component::RayColliderComponent>(
			"GroundStateAttachSystem",
			[](
				Engine::ECS::Chunk* a_pChunk,
				uint32_t a_count,
				const Engine::ECS::SystemContext& a_ctx,
				const Component::RayColliderComponent*
				)
			{
				const auto _typeID = a_ctx.pWorld->GetCompTypeID<Component::GroundStateComponent>();
				if (!Engine::ECS::IsValidTypeID(_typeID)) return;

				// 反復中なので予約する。反映は Start フェーズの直後(ActiveTag への遷移の前)
				for (uint32_t _i = 0; _i < a_count; ++_i)
				{
					a_ctx.pWorld->ReserveAddComponent(_typeID, a_pChunk->entityData[_i]);
				}
			},
			Engine::ECS::Exclude<Component::GroundStateComponent>{}
		);

		//--------------------------------------------------------------------------
		// 足元のレイ
		//--------------------------------------------------------------------------
		a_world.ActiveTask<const Component::ColliderComponent, const Component::RayColliderComponent, Component::LocalTransformComponent, Component::DesiredVelocityComponent, Component::GroundStateComponent>(
			Engine::ECS::ESystemPhase::Physics,
			"RayCollisionSystem",
			RunRayCollision
		)
		// 順序 : 積分で動かした後の位置を地面へ合わせる(積分 → 接地 → 押し出し → 当たり判定)。
		// 積分は速度を読み、こちらは速度を書くので、向きを決めないと「接地が先」に並ぶ
		.ReadsResource<Engine::Physics::PhysicsWorld>()
		.After({ "PositionIntegrationSystem", "MovementIntegrationSystem" })
		// 速度は書き換えるだけでなく読んでもいる(上昇中はスナップしない)。
		// 読みを宣言しておくと、速度を書く Gravity / RobotBoost / ChargeDash の後ろに並ぶ
		.Reads<Component::DesiredVelocityComponent>();
	}
}
