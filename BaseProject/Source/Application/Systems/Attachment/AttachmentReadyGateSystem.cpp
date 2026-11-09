#include "AttachmentReadyGateSystem.h"

#include "Engine/ECS/World/World.h"

#include "Engine/Resource/Manager/ResourceManager/ResourceManager.h"

#include "Application/Components/Transform/FollowAnimationNodeComponent.h"
#include "Engine/ECS/Component/HierarchyComponent.h"
#include "Application/Components/Render/ModelComponent.h"
#include "Engine/ECS/Resource/ResourceWaitResource.h"

namespace App::System
{
	void AttachmentReadyGateSystem::Init(Engine::ECS::World& a_world)
	{
		a_world.AwakeTask<const Component::FollowAnimationNodeComponent, const Engine::ECS::HierarchyComponent>(
			Engine::ECS::ESystemType::Awake,
			"AttachmentReadyGateSystem",
			[](
				Engine::ECS::Chunk* a_pChunk,
				uint32_t a_count,
				const Engine::ECS::SystemContext& a_ctx,
				Engine::ECS::AwakeTag* /*a_awakeTag*/,
				const Component::FollowAnimationNodeComponent* /*a_pFollowArray*/,
				const Engine::ECS::HierarchyComponent* a_pHierarchyArray
			)
			{
				auto& _wait = a_ctx.pWorld->RefResource<Engine::ECS::ResourceWaitResource>();
				auto& _resourceManager = *a_ctx.pServices->pResourceManager;

				for (uint32_t _i = 0; _i < a_count; ++_i)
				{
					const Engine::ECS::HierarchyComponent& _hierarchyComp = a_pHierarchyArray[_i];

					// 親がまだ結びついていない。
					// 親を持つはずなのに解決されていないだけなので、繋がるまで待つ。
					// 親を持たない構成(設定漏れ)で永久に止まらないよう、
					// GUIDが入っているときだけ待つ
					if (_hierarchyComp.parentID == Engine::ECS::Limits::INVALID_ENTITY)
					{
						if (_hierarchyComp.parentGUID.IsValid())
						{
							_wait.AddWait(a_pChunk->entityData[_i]);
						}
						continue;
					}

					// 親がモデルを持たない構成なら、待つものがない
					const auto* _pParentModelComp = a_ctx.pWorld->RefData<Component::ModelComponent>(_hierarchyComp.parentID);
					if (!_pParentModelComp) continue;
					if (_pParentModelComp->modelGUID == Core::DEFAULT_GUID) continue;

					// 待つのは読込中のときだけ。
					// Failed をここで待たせると、もう届かないものを永久に待つことになる
					const auto _state = _resourceManager.GetState(_pParentModelComp->handle);
					if (_state != Engine::Resource::EResourceState::Loading) continue;

					_wait.AddWait(a_pChunk->entityData[_i]);
				}
			}
		)
		// 順序 : 待ちの登録(ResourceWaitResource)は書き手同士なので向きを決めておく
		.After("ModelReadyGateSystem")
		// 絞り込みに使わない読み書き : 親のモデル、待ちの登録
		.Reads<Component::ModelComponent>()
		.WritesResource<Engine::ECS::ResourceWaitResource>();
	}
}
