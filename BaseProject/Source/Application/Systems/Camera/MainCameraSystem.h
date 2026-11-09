#pragma once

namespace Engine::ECS { class World; }

namespace App::System
{
	// 映すカメラ(CameraParamComponent.isActive が立っているもの)を1台選び、
	// SingletonEntityResource.mainCamera へ書き込むシステム。
	class MainCameraSystem
	{
	public:

		static void Init(Engine::ECS::World& a_world);
	};
}
