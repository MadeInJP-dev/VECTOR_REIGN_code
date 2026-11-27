#include "BoidRegisterSpatialSystem.h"

#include "Engine/ECS/World/World.h"
#include "Application/Components/Movement/DesiredVelocityComponent.h"
#include "Application/Components/Transform/LocalTransformComponent.h"
#include "../../../Components/Boid/Tag/FishTestTag.h"
#include "../../../Components/Boid/Spatial/BoidSpatialComponent.h"

#include "../../../WorldResource/Boid/BoidSpatialPartitioning.h"

namespace App::System
{
	void App::System::BoidRegisterSpatialSystem::Init(Engine::ECS::World& a_world)
	{
		a_world.CustomTask(
			Engine::ECS::ESystemPhase::PreUpdate,
			"BoidRegisterSpatialSystem",
			Engine::ECS::ReadList<
				Component::LocalTransformComponent, 
				Component::DesiredVelocityComponent>{},
			Engine::ECS::WriteList<Component::BoidSpatialComponent>{},
			[](const Engine::ECS::SystemContext& a_ctx)
			{
				if (!a_ctx.pWorld) return;

				WorldResource::BoidSpatialPartitioning& _spatial = a_ctx.pWorld->RefResource<WorldResource::BoidSpatialPartitioning>();

				// ボイド空間内のバッファをクリア
				_spatial.EntriesClear(100000);

				// 全ボイドを登録
				a_ctx.pWorld->ForEach<
					const Engine::ECS::ActiveTag,
					const Component::LocalTransformComponent,
					const Component::DesiredVelocityComponent,
					Component::BoidSpatialComponent>(
						[&_spatial](
							Engine::ECS::Chunk* a_pChunk,
							uint32_t a_count,
							const Engine::ECS::ActiveTag*,
							const Component::LocalTransformComponent* a_trsArray,
							const Component::DesiredVelocityComponent* a_velArray,
							Component::BoidSpatialComponent* a_spatialArray
							)
						{
							for (uint32_t _i = 0; _i < a_count; ++_i)
							{
								a_spatialArray[_i].gridIndex = _spatial.Register(
									a_trsArray[_i].pos, 
									a_velArray[_i].value
								);
							}
						}
					);

				// 全登録が終わった際に空間をソート
				_spatial.Build();
			}
		).WritesResource<WorldResource::BoidSpatialPartitioning>();
	}
}