#pragma once

namespace Engine::ECS { class World; }

namespace App::System
{
	class DebrisEmitterSystem
	{
	public:
		static void Init(Engine::ECS::World& a_world);
	};
}
