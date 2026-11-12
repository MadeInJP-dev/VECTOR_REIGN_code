#include "AnimatorSystem.h"

#include "Engine/ECS/World/World.h"
#include "Engine/Resource/Manager/ResourceManager/ResourceManager.h"
#include "Engine/Graphics/Animation/AnimatorInstance/AnimatorInstance.h"

#include "Application/Components/Render/ModelComponent.h"
#include "Application/Components/Animation/AnimatorComponent.h"
#include "Application/Components/Animation/NodePoseComponent.h"

namespace App::System
{
	void AnimatorSystem::Init(Engine::ECS::World& a_world)
	{
		using InstancePool = Engine::Pool::ItemPool<Engine::Graphics::Animation::AnimatorInstance>;
		using NodePosePool = Engine::Pool::RangePool<Engine::Resource::NodePoseMatrix>;

		// ノードポーズは書くので非 const(後ろの加算・腰のひねり・構えとの順序の辺はこれで張られる)。
		// 自分のチャンクのインスタンスとプールの自分の範囲だけを書くので、ワーカーで回す
		a_world.ActiveTask<const Component::ModelComponent, const Component::AnimatorComponent, Component::NodePoseComponent>(
			Engine::ECS::ESystemPhase::Animation,
			"AnimatorSystem",
			[](
				Engine::ECS::Chunk* /*a_pChunk*/,
				uint32_t a_count,
				const Engine::ECS::SystemContext& a_ctx,
				const Component::ModelComponent* a_modelArray,
				const Component::AnimatorComponent* a_animatorArray,
				Component::NodePoseComponent* a_nodePoseArray
			)
			{
				auto& _instancePool = a_ctx.pWorld->RefResource<InstancePool>();
				auto& _nodePosePool = a_ctx.pWorld->RefResource<NodePosePool>();

				Engine::Graphics::Animation::AnimatorUpdateContext _updateCtx;
				_updateCtx.pResourceManager = a_ctx.pServices->pResourceManager;
				_updateCtx.dt = a_ctx.dt;
				_updateCtx.isBuildPose = false;		// world とボーン行列は、移行の間は CalcNode / Skinning が作る

				for (uint32_t _i = 0; _i < a_count; ++_i)
				{
					const Component::AnimatorComponent& _animComp = a_animatorArray[_i];
					if (!_animComp.pAnimator) continue;

					auto* _pInstance = _instancePool.Ref(_animComp.instanceHandle);
					if (!_pInstance) continue;

					const auto* _pModel = a_ctx.pServices->pResourceManager->Get(a_modelArray[_i].handle);
					if (!_pModel) continue;

					_updateCtx.pAnimator = _animComp.pAnimator;
					_updateCtx.pModel = _pModel;
					_pInstance->Update(_updateCtx, _nodePosePool.RefRange(a_nodePoseArray[_i].nodePoseHandle), {});
				}
			}
		).OnWorker()
		// インスタンスの状態を進める(パラメーターは PreUpdate で書かれている)
		.WritesResource<InstancePool>();
	}
}
