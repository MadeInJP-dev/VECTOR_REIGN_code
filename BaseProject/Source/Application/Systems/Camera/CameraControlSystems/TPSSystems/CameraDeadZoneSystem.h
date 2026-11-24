#pragma once

namespace Engine::ECS { class World; }

namespace App::System
{
	/// <summary>CameraFramingComponent を持つカメラのピボットを、自機が画面の枠から出たぶんだけ動かすシステム</summary>
	class CameraDeadZoneSystem
	{
	public:

		static void Init(Engine::ECS::World& a_world);
	};
}
