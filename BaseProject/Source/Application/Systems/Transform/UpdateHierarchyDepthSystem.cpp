#include "UpdateHierarchyDepthSystem.h"

#include "Engine/ECS/World/World.h"

#include "Engine/ECS/Component/HierarchyComponent.h"
#include "Engine/ECS/Resource/HierarchyResource.h"

namespace App::System
{
	void UpdateHierarchyDepthSystem::Init(Engine::ECS::World& a_world)
	{
		a_world.ActiveTask<const Engine::ECS::HierarchyComponent>(
			Engine::ECS::ESystemType::PreUpdate,
			"UpdateHierarchyDepthSystem",
			[]
			(
				Engine::ECS::Chunk* /*a_pChunk*/,
				uint32_t a_count,
				const Engine::ECS::SystemContext& a_ctx,
				Engine::ECS::ActiveTag* /*a_tags*/,
				const Engine::ECS::HierarchyComponent* a_hierarychyArray
			)
			{
				// 参照
				auto& _hRes = a_ctx.pWorld->RefResource<Engine::ECS::HierarchyResource>();
				if (!_hRes.isDirty) return;

				// 階層変更の可能性があるのなら走査して検出する
				for (size_t _i = 0; _i < a_count; ++_i)
				{
					const auto& _hComp = a_hierarychyArray[_i];

					// 最大深度が更新されていたら変更
					if (_hComp.depth > _hRes.maxDepth)
					{
						ENGINE_LOG("階層に変更がありました : %u -> %u", _hRes.maxDepth, _hComp.depth);
						_hRes.maxDepth = _hComp.depth;
					}
				}
			}
		)
		.WritesResource<Engine::ECS::HierarchyResource>();
	}
}
