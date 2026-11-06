#include "MaterialOverrideFixupSystem.h"

#include "Application/ECS/World/APPWorld.h"

#include "Application/Components/Core/PhaseTag/PostDeserializeTag.h"
#include "Application/Components/Render/MaterialOverrideComponent.h"
#include "Engine/Resource/Manager/ResourceManager/ResourceManager.h"

namespace App::System
{
	void MaterialOverrideFixupSystem::Init(App::ECS::APPWorld& a_world)
	{
		a_world.PostDeserializeTask<Component::MaterialOverrideComponent>(
			Engine::ECS::ESystemType::PostDeserialize,
			"MaterialOverrideFixupSystem",
			[](
				Engine::ECS::Chunk* /*a_pChunk*/,
				uint32_t a_count,
				const Engine::ECS::SystemContext& a_ctx,
				Component::PostDeserializeTag* /*a_tag*/,
				Component::MaterialOverrideComponent* a_overrideArray
			)
			{
				auto& _resourceManager = *a_ctx.pServices->pResourceManager;
				for (uint32_t _i = 0; _i < a_count; ++_i)
				{
					Component::MaterialOverrideComponent& _comp = a_overrideArray[_i];
					_comp.count = (std::min)(_comp.count, Component::MaterialOverrideComponent::MAX_OVERRIDES);

					for (uint32_t _j = 0; _j < _comp.count; ++_j)
					{
						const auto& _entry = _comp.entries[_j];
						auto& _resolved = _comp.resolved[_j];
						_resolved.slotID = _entry.slotID;
						_resolved.handle = {};

						// 読み込みを要求するだけ(届くまでは描画がモデルの枠のマテリアルで描く)
						if (_entry.materialGUID.IsValid())
						{
							_resourceManager.RequestLoad(_resolved.handle, _entry.materialGUID);
						}
					}
				}
			}
		);
	}
}
