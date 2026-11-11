#pragma once

namespace Engine::ECS { class World; }

namespace App::System
{
	// CameraFramingComponent を持つカメラのピボットを、自機が画面の枠から出たぶんだけ動かすシステム
	class CameraDeadZoneSystem
	{
	public:

		static void Init(Engine::ECS::World& a_world);
	};
}
