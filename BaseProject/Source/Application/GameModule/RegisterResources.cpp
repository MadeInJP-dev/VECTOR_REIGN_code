#include "GameModule.h"

#include "Engine/ECS/World/World.h"

#include "Application/WorldResource/SingletonEntityResource.h"

namespace App::GameModule
{
	void RegisterResources(Engine::ECS::ResourceMetaRegistry& a_registry)
	{
		// 名前は保存データのキーなので変えない
		a_registry.RegisterType<WorldResource::SingletonEntityResource>("SingletonEntityResource");
	}
}
