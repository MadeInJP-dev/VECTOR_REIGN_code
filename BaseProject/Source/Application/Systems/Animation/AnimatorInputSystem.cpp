#include "AnimatorInputSystem.h"

#include "Engine/ECS/World/World.h"

#include "Application/Components/Animation/AnimatorComponent.h"
#include "Application/Components/Animation/AnimatorInputComponent.h"
#include "Application/Components/Transform/LocalTransformComponent.h"
#include "Application/Components/Movement/LookAngleComponent.h"
#include "Application/Components/Combat/LockOnTargetComponent.h"
#include "Application/Components/Movement/DesiredVelocityComponent.h"
#include "Application/Components/Movement/ActualVelocityComponent.h"
#include "Application/Components/Physics/GroundStateComponent.h"
#include "Application/Components/Movement/ChargeDashComponent.h"
#include "Application/Components/Movement/BoostStateComponent.h"

namespace App::System
{
	namespace
	{
		/// <summary>
		/// 1体ぶんの入力を書く(持っているコンポーネントだけ引く)
		/// </summary>
		/// <param name="a_ctx">システムの文脈</param>
		/// <param name="a_entity">エンティティ</param>
		/// <param name="a_trs">機体の位置と向き</param>
		/// <param name="a_rInput">書き込み先</param>
		void WriteInput(const Engine::ECS::SystemContext& a_ctx, const Engine::ECS::Entity& a_entity, const Component::LocalTransformComponent& a_trs, Engine::Graphics::Animation::AnimatorInput& a_rInput)
		{
			auto& _world = *a_ctx.pWorld;

			a_rInput.bodyRotation = Math::Quaternion(a_trs.quat);
			a_rInput.bodyPosition = Math::Vector3(a_trs.pos);

			if (const auto* _pLook = _world.RefData<Component::LookAngleComponent>(a_entity))
			{
				a_rInput.lookYawDeg = _pLook->Yaw;
				a_rInput.lookPitchDeg = _pLook->Pitch;
			}

			a_rInput.isLocked = false;
			if (const auto* _pLockOn = _world.RefData<Component::LockOnTargetComponent>(a_entity))
			{
				a_rInput.isLocked = _pLockOn->IsLocked();
				a_rInput.lockedPosition = Math::Vector3(_pLockOn->lockedPos);
			}

			a_rInput.desiredVelocity = {};
			if (const auto* _pDesired = _world.RefData<Component::DesiredVelocityComponent>(a_entity))
			{
				a_rInput.desiredVelocity = Math::Vector3(_pDesired->value);
			}

			a_rInput.hasActualVelocity = false;
			if (const auto* _pActual = _world.RefData<Component::ActualVelocityComponent>(a_entity))
			{
				a_rInput.hasActualVelocity = true;
				a_rInput.actualVelocity = Math::Vector3(_pActual->value);
			}

			a_rInput.hasGroundState = false;
			a_rInput.isGround = true;
			if (const auto* _pGround = _world.RefData<Component::GroundStateComponent>(a_entity))
			{
				a_rInput.hasGroundState = true;
				a_rInput.isGround = _pGround->isGround;
			}

			a_rInput.isChargeDashing = false;
			if (const auto* _pDash = _world.RefData<Component::ChargeDashComponent>(a_entity))
			{
				a_rInput.isChargeDashing = _pDash->isDashing;
			}

			a_rInput.isBoost = false;
			if (const auto* _pBoost = _world.RefData<Component::BoostStateComponent>(a_entity))
			{
				a_rInput.isBoost = _pBoost->isBoosting || (_pBoost->tapBoostTimer > 0.0f);
			}
		}
	}

	void AnimatorInputSystem::Init(Engine::ECS::World& a_world)
	{
		// 自分のチャンクの入力だけを書く(ほかのコンポーネントは読むだけ)ので、ワーカーで回す
		a_world.ActiveTask<const Component::AnimatorComponent, const Component::LocalTransformComponent, Component::AnimatorInputComponent>(
			Engine::ECS::ESystemPhase::Animation,
			"AnimatorInputSystem",
			[](
				Engine::ECS::Chunk* a_pChunk,
				uint32_t a_count,
				const Engine::ECS::SystemContext& a_ctx,
				const Component::AnimatorComponent* /*a_animatorArray*/,	// アニメーションするものの目印
				const Component::LocalTransformComponent* a_trsArray,
				Component::AnimatorInputComponent* a_inputArray
			)
			{
				for (uint32_t _i = 0; _i < a_count; ++_i)
				{
					WriteInput(a_ctx, a_pChunk->entityData[_i], a_trsArray[_i], a_inputArray[_i].input);
				}
			}
		).OnWorker()
		// 絞り込みに使わない読み : 持っているときだけ引く
		.Reads<Component::LookAngleComponent, Component::LockOnTargetComponent, Component::DesiredVelocityComponent,
			Component::ActualVelocityComponent, Component::GroundStateComponent, Component::ChargeDashComponent, Component::BoostStateComponent>()
		.Before("AnimatorSystem");
	}
}
