#include "AnimatorSystem.h"

#include "Engine/ECS/World/World.h"
#include "Engine/Resource/Manager/ResourceManager/ResourceManager.h"
#include "Engine/Graphics/Animation/AnimatorInstance/AnimatorInstance.h"

#include "Application/Components/Render/ModelComponent.h"
#include "Application/Components/Animation/AnimatorComponent.h"
#include "Application/Components/Animation/NodePoseComponent.h"
#include "Application/Components/Animation/AnimatorInputComponent.h"
#include "Application/Components/Animation/SkeletonPoseComponent.h"

namespace App::System
{
	void AnimatorSystem::Init(Engine::ECS::World& a_world)
	{
		using InstancePool = Engine::Pool::ItemPool<Engine::Graphics::Animation::AnimatorInstance>;
		using NodePosePool = Engine::Pool::RangePool<Engine::Resource::NodePoseMatrix>;
		using BonePool = Engine::Pool::RangePool<Engine::Resource::BoneMatrix>;

		//--------------------------------------------------------------------------------------
		// 作り直し : エディターで設計図の構成(レイヤー・ノード)を変えたら、インスタンスを作り直す。
		// プールを伸ばすのでメインスレッドで、進める前に行う
		//--------------------------------------------------------------------------------------
		a_world.ActiveTask<const Component::ModelComponent, const Component::AnimatorComponent, Component::NodePoseComponent, Component::SkeletonPoseComponent>(
			Engine::ECS::ESystemPhase::Animation,
			"AnimatorSystem_Rebuild",
			[](
				Engine::ECS::Chunk* /*a_pChunk*/,
				uint32_t a_count,
				const Engine::ECS::SystemContext& a_ctx,
				const Component::ModelComponent* a_modelArray,
				const Component::AnimatorComponent* a_animatorArray,
				Component::NodePoseComponent* a_nodePoseArray,
				Component::SkeletonPoseComponent* a_skeletonArray
			)
			{
				auto& _instancePool = a_ctx.pWorld->RefResource<InstancePool>();

				for (uint32_t _i = 0; _i < a_count; ++_i)
				{
					const Component::AnimatorComponent& _animComp = a_animatorArray[_i];
					if (!_animComp.pAnimator) continue;

					auto* _pInstance = _instancePool.Ref(_animComp.instanceHandle);
					if (!_pInstance || !_pInstance->IsStale(*_animComp.pAnimator)) continue;

					const auto* _pModel = a_ctx.pServices->pResourceManager->Get(a_modelArray[_i].handle);
					if (!_pModel) continue;

					// 範囲も取り直すので、ポーズのコンポーネントのハンドルも差し替える
					_pInstance->Init(*_animComp.pAnimator, *_pModel, a_ctx.pWorld->RefResource<NodePosePool>(), a_ctx.pWorld->RefResource<BonePool>());
					a_nodePoseArray[_i].nodePoseHandle = _pInstance->GetNodePoseHandle();
					a_skeletonArray[_i].skeletonPoseHandle = _pInstance->GetSkeletonPoseHandle();
				}
			}
		)
		.WritesResource<InstancePool, NodePosePool, BonePool>()
		.Before("AnimatorSystem");


		// ノードポーズは書くので非 const(後ろの加算・腰のひねり・構えとの順序の辺はこれで張られる)。
		// 自分のチャンクのインスタンスとプールの自分の範囲だけを書くので、ワーカーで回す
		a_world.ActiveTask<const Component::ModelComponent, const Component::AnimatorComponent, const Component::AnimatorInputComponent, Component::NodePoseComponent>(
			Engine::ECS::ESystemPhase::Animation,
			"AnimatorSystem",
			[](
				Engine::ECS::Chunk* /*a_pChunk*/,
				uint32_t a_count,
				const Engine::ECS::SystemContext& a_ctx,
				const Component::ModelComponent* a_modelArray,
				const Component::AnimatorComponent* a_animatorArray,
				const Component::AnimatorInputComponent* a_inputArray,
				Component::NodePoseComponent* a_nodePoseArray
			)
			{
				auto& _instancePool = a_ctx.pWorld->RefResource<InstancePool>();
				auto& _nodePosePool = a_ctx.pWorld->RefResource<NodePosePool>();

				Engine::Graphics::Animation::AnimatorUpdateContext _updateCtx;
				_updateCtx.pResourceManager = a_ctx.pServices->pResourceManager;
				_updateCtx.dt = a_ctx.dt;
				_updateCtx.isApplyPoseModifiers = false;	// 加算・腰のひねり・構えは、移行の間は旧システムが掛ける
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
					_updateCtx.pInput = &a_inputArray[_i].input;
					_pInstance->Update(_updateCtx, _nodePosePool.RefRange(a_nodePoseArray[_i].nodePoseHandle), {});
				}
			}
		).OnWorker()
		// インスタンスの状態を進める(パラメーターは PreUpdate で書かれている)
		.WritesResource<InstancePool>();
	}
}
