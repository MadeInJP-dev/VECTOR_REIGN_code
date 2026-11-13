#include "AnimatorSystem.h"

#include "Engine/ECS/World/World.h"
#include "Engine/Resource/Manager/ResourceManager/ResourceManager.h"
#include "Engine/Graphics/Animation/AnimatorInstance/AnimatorInstance.h"

#include "Application/Components/Render/ModelComponent.h"
#include "Application/Components/Animation/AnimatorComponent.h"
#include "Application/Components/Animation/AnimatorInputComponent.h"

namespace App::System
{
	void AnimatorSystem::Init(Engine::ECS::World& a_world)
	{
		using InstancePool = Engine::Pool::ItemPool<Engine::Graphics::Animation::AnimatorInstance>;
		using NodePosePool = Engine::Pool::RangePool<Engine::Resource::NodePoseMatrix>;
		using BonePool = Engine::Pool::RangePool<Engine::Resource::BoneMatrix>;

		//--------------------------------------------------------------------------------------
		// 作り直し : 指す設計図が変わった(エディターで選び直した・読み直した)か、
		// 設計図の構成(レイヤー・ノード・ポーズ処理)が変わったら、インスタンスを作り直す。
		// 範囲も取り直してプールを伸ばすのでメインスレッドで、進める前に行う
		//--------------------------------------------------------------------------------------
		a_world.ActiveTask<const Component::ModelComponent, Component::AnimatorComponent>(
			Engine::ECS::ESystemPhase::Animation,
			"AnimatorSystem_Rebuild",
			[](
				Engine::ECS::Chunk* /*a_pChunk*/,
				uint32_t a_count,
				const Engine::ECS::SystemContext& a_ctx,
				const Component::ModelComponent* a_modelArray,
				Component::AnimatorComponent* a_animatorArray
			)
			{
				auto& _instancePool = a_ctx.pWorld->RefResource<InstancePool>();
				const auto& _resourceManager = *a_ctx.pServices->pResourceManager;

				for (uint32_t _i = 0; _i < a_count; ++_i)
				{
					Component::AnimatorComponent& _animComp = a_animatorArray[_i];

					auto* _pInstance = _instancePool.Ref(_animComp.instanceHandle);
					if (!_pInstance) continue;

					const Component::ModelComponent& _modelComp = a_modelArray[_i];
					const auto* _pModel = _resourceManager.Get(_modelComp.handle);
					if (!_pModel) continue;

					// 古い pAnimator は消えている(読み直した)ことがあるので、選び直した方と番地だけ比べ、中身は新しい方で見る
					const Engine::Graphics::Animation::Animator& _animator = Component::SelectAnimator(_resourceManager, _animComp, _modelComp.modelGUID);
					if (&_animator == _animComp.pAnimator && !_pInstance->IsStale(_animator)) continue;

					_pInstance->Init(_animator, *_pModel, a_ctx.pWorld->RefResource<NodePosePool>(), a_ctx.pWorld->RefResource<BonePool>());
					_animComp.pAnimator = &_animator;
				}
			}
		)
		.WritesResource<InstancePool, NodePosePool, BonePool>()
		.Before("AnimatorSystem");

		//--------------------------------------------------------------------------------------
		// 1フレーム進める : 遷移・クリップ・レイヤーの合成・ポーズ処理・world・ボーン行列。
		// 書くのは自分のインスタンスと、プールの中の自分の範囲だけなのでワーカーで回す。
		// ポーズを読む側(追従・損傷エフェクト・描画)は、ReadsResource でこのタスクの後ろに並ぶ
		//--------------------------------------------------------------------------------------
		a_world.ActiveTask<const Component::ModelComponent, const Component::AnimatorComponent, const Component::AnimatorInputComponent>(
			Engine::ECS::ESystemPhase::Animation,
			"AnimatorSystem",
			[](
				Engine::ECS::Chunk* /*a_pChunk*/,
				uint32_t a_count,
				const Engine::ECS::SystemContext& a_ctx,
				const Component::ModelComponent* a_modelArray,
				const Component::AnimatorComponent* a_animatorArray,
				const Component::AnimatorInputComponent* a_inputArray
			)
			{
				auto& _instancePool = a_ctx.pWorld->RefResource<InstancePool>();
				auto& _nodePosePool = a_ctx.pWorld->RefResource<NodePosePool>();
				auto& _bonePool = a_ctx.pWorld->RefResource<BonePool>();

				Engine::Graphics::Animation::AnimatorUpdateContext _updateCtx;
				_updateCtx.pResourceManager = a_ctx.pServices->pResourceManager;
				_updateCtx.dt = a_ctx.dt;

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
					_pInstance->Update(_updateCtx,
						_nodePosePool.RefRange(_pInstance->GetNodePoseHandle()),
						_bonePool.RefRange(_pInstance->GetSkeletonPoseHandle()));
				}
			}
		).OnWorker()
		// インスタンスの状態と、プールの自分の範囲(ノードポーズ・ボーン行列)を書く
		.WritesResource<InstancePool, NodePosePool, BonePool>();
	}
}
