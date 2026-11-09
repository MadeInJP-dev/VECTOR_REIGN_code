#include "CollisionEventClearSystem.h"

#include "Engine/ECS/World/World.h"
#include "Engine/ECS/Component/CollisionEvent.h"

namespace App::System
{
	void CollisionEventClearSystem::Init(Engine::ECS::World& a_world)
	{
		// 自分のチャンクの配列を消すだけ(ボイド数千体ぶん)なので、ワーカーで回す
		a_world.ActiveJobTask<Engine::ECS::CollisionEvent>(
			Engine::ECS::ESystemType::PreUpdate,
			"CollisionEventClearSystem",
			[](
				Engine::ECS::Chunk* /*a_pChunk*/,
				uint32_t a_count,
				const Engine::ECS::SystemContext& /*a_ctx*/,
				Engine::ECS::ActiveTag* /*a_tags*/,
				Engine::ECS::CollisionEvent* a_eventArray
				)
			{
				for (size_t _i = 0; _i < a_count; ++_i)
				{
					a_eventArray[_i].other = Engine::ECS::Limits::INVALID_ENTITY;
				}
			}
		);
	}
}
