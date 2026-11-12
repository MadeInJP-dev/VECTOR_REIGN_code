#include "StateMachineFixupSystem.h"

#include "Engine/ECS/World/World.h"

#include "Engine/ECS/Components/Lifecycle/PostDeserializeTag.h"
#include "Application/Components/Animation/AnimatorComponent.h"
#include "Application/Components/Animation/UpperAnimatorComponent.h"

#include "Engine/Resource/Data/AnimatorAsset/AnimatorAsset.h"

namespace App::System
{
	namespace
	{
		/// <summary>
		/// 旧アセットのハンドルを GUID から引く
		/// </summary>
		/// <remarks>
		/// 移行の間は、遷移とレイヤーはアニメーターのインスタンス(AnimationModelStartSystem で作る)が持つ。
		/// ここで引くのは、変換の元と、加算ポーズのボーン定義(AdditivePoseLinkSystem が読む)のため
		/// </remarks>
		/// <param name="a_ctx">システムの文脈</param>
		/// <param name="a_rLayer">旧レイヤー</param>
		void FixupLayer(const Engine::ECS::SystemContext& a_ctx, Component::AnimatorLayer& a_rLayer)
		{
			if (a_rLayer.animatorGUID == Core::DEFAULT_GUID) return;
			a_ctx.pServices->pResourceManager->LoadImmediate(a_rLayer.animatorHandle, a_rLayer.animatorGUID);
		}
	}

	void StateMachineFixupSystem::Init(Engine::ECS::World& a_world)
	{
		a_world.PostDeserializeTask<Component::AnimatorComponent>(
			"StateMachineFixupSystem",
			[]
			(
				Engine::ECS::Chunk* /*a_pChunk*/,
				uint32_t a_count,
				const Engine::ECS::SystemContext& a_ctx,
				Component::AnimatorComponent* a_animatorArray
			)
			{
				for (size_t _i = 0; _i < a_count; ++_i)
				{
					FixupLayer(a_ctx, a_animatorArray[_i].baseLayer);
				}
			}
		);

		// 上に重ねるレイヤー
		a_world.PostDeserializeTask<Component::UpperAnimatorComponent>(
			"StateMachineFixupSystem_Upper",
			[]
			(
				Engine::ECS::Chunk* /*a_pChunk*/,
				uint32_t a_count,
				const Engine::ECS::SystemContext& a_ctx,
				Component::UpperAnimatorComponent* a_animatorArray
			)
			{
				for (size_t _i = 0; _i < a_count; ++_i)
				{
					FixupLayer(a_ctx, a_animatorArray[_i].layer);
				}
			}
		);
	}
}
