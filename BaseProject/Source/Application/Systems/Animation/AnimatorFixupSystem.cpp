#include "AnimatorFixupSystem.h"

#include "Engine/ECS/World/World.h"
#include "Engine/Resource/Manager/ResourceManager/ResourceManager.h"

#include "Application/Components/Animation/AnimatorComponent.h"

namespace App::System
{
	void AnimatorFixupSystem::Init(Engine::ECS::World& a_world)
	{
		a_world.PostDeserializeTask<Component::AnimatorComponent>(
			"AnimatorFixupSystem",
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
					Component::AnimatorComponent& _comp = a_animatorArray[_i];
					if (_comp.animatorGUID == Core::DEFAULT_GUID) continue;

					// インスタンスを作る(Start)までに実体が要るので、ここで読み終える
					a_ctx.pServices->pResourceManager->LoadImmediate(_comp.animatorHandle, _comp.animatorGUID);
				}
			}
		);
	}
}
