#include "HitEventClearSystem.h"

#include "Engine/ECS/World/World.h"

#include "Application/WorldResource/HitEventResource.h"

namespace App::System
{
	void HitEventClearSystem::Init(Engine::ECS::World& a_world)
	{
		// コンポーネントを回さないのでカスタムタスクで登録する(フレームに1回だけ走る)
		a_world.CustomTask(
			Engine::ECS::ESystemPhase::PreUpdate,
			"HitEventClearSystem",
			Engine::ECS::ReadList<>{},
			Engine::ECS::WriteList<>{},
			[](const Engine::ECS::SystemContext& a_ctx)
			{
				if (!a_ctx.pWorld) return;
				if (!a_ctx.pWorld->HasResource<WorldResource::HitEventResource>()) return;

				a_ctx.pWorld->RefResource<WorldResource::HitEventResource>().Clear();
			}
		)
		.WritesResource<WorldResource::HitEventResource>();
	}
}
