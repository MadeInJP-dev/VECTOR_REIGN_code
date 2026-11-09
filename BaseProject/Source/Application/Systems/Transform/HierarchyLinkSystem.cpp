#include "HierarchyLinkSystem.h"

#include "Engine/ECS/World/World.h"

#include "Engine/ECS/Component/GUIDComponent.h"
#include "Engine/ECS/Component/HierarchyComponent.h"

namespace App::System
{
	void HierarchyLinkSystem::Init(Engine::ECS::World& a_world)
	{
		a_world.AwakeTask<const Engine::ECS::GUIDComponent, Engine::ECS::HierarchyComponent>(
			// AwakeTag を見るので Awake フェーズで回す。
			// 親IDを解決する側なので、これを待つ AttachmentReadyGateSystem より前に
			// 走る必要がある(HierarchyComponent の読み書きで順序が確定する)
			Engine::ECS::ESystemType::Awake,
			"HierarchyLinkSystem",
			[](
				Engine::ECS::Chunk* /*a_pChunk*/,
				uint32_t a_count,
				const Engine::ECS::SystemContext& a_ctx,
				Engine::ECS::AwakeTag* /*a_tag*/,
				const Engine::ECS::GUIDComponent* /*a_guidArray*/,
				Engine::ECS::HierarchyComponent* a_hierarchyArray
				)
			{
				for (size_t _i = 0; _i < a_count; ++_i)
				{
					Engine::ECS::HierarchyComponent& _hieComp = a_hierarchyArray[_i];

					// ターゲットGUIDがあるのなら
					if (_hieComp.parentGUID != Core::DEFAULT_GUID)
					{
						_hieComp.parentID = a_ctx.pWorld->GetEntity(_hieComp.parentGUID);
					}
				}
			}
		);
	}
}
