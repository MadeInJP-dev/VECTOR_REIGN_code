#include "AnimatorFreeSystem.h"

#include "Engine/ECS/World/World.h"
#include "Engine/Graphics/Animation/AnimatorInstance/AnimatorInstance.h"

#include "Application/Components/Animation/AnimatorComponent.h"

namespace App::System
{
	void AnimatorFreeSystem::Init(Engine::ECS::World& a_world)
	{
		using InstancePool = Engine::Pool::ItemPool<Engine::Graphics::Animation::AnimatorInstance>;
		using NodePosePool = Engine::Pool::RangePool<Engine::Resource::NodePoseMatrix>;
		using BonePool = Engine::Pool::RangePool<Engine::Resource::BoneMatrix>;

		a_world.ReleaseTask<Component::AnimatorComponent>(
			"AnimatorFreeSystem",
			[](
				Engine::ECS::Chunk*,
				uint32_t a_count,
				const Engine::ECS::SystemContext& a_ctx,
				Component::AnimatorComponent* a_animatorArray
			)
			{
				auto& _instancePool = a_ctx.pWorld->RefResource<InstancePool>();
				auto& _nodePosePool = a_ctx.pWorld->RefResource<NodePosePool>();
				auto& _bonePool = a_ctx.pWorld->RefResource<BonePool>();

				for (uint32_t _i = 0; _i < a_count; ++_i)
				{
					Component::AnimatorComponent& _animComp = a_animatorArray[_i];

					// ポーズの範囲を返してから、インスタンスをプールから消す
					if (auto* _pInstance = _instancePool.Ref(_animComp.instanceHandle))
					{
						_pInstance->Release(_nodePosePool, _bonePool);
						_instancePool.Remove(_animComp.instanceHandle);
					}
					_animComp.instanceHandle = {};
					_animComp.pAnimator = nullptr;
				}
			}
		)
		// インスタンスと、インスタンスが持つポーズの範囲を返す
		.WritesResource<InstancePool, NodePosePool, BonePool>();
	}
}
