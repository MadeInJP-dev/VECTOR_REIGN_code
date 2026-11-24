#pragma once

namespace Engine::ECS { class World; }

namespace App::System
{
	class LookAroundSystem
	{
	public:
		static void Init(Engine::ECS::World& a_world);
	};
}
