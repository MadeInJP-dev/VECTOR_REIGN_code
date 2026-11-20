#include "GameModule.h"

#include "Engine/ECS/World/World.h"

#include "Application/WorldResource/SingletonEntityResource.h"
#include "Application/Object/UI/Manager/UIManager.h"

namespace App::GameModule
{
	void RegisterResources(Engine::ECS::ResourceMetaRegistry& a_registry)
	{
		// 名前は保存データのキーなので変えない
		a_registry.RegisterType<WorldResource::SingletonEntityResource>("SingletonEntityResource");

		// 保存はしない。エディターの Resources タブへ UI の一覧を出すためだけに載せる
		a_registry.RegisterType<Object::UIManager>("UIManager");
	}
}
