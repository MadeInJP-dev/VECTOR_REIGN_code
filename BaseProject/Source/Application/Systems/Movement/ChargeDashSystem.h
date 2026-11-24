#pragma once

namespace Engine::ECS { class World; }

namespace App::System
{
	class ChargeDashSystem
	{
	public:

		static void Init(Engine::ECS::World& a_world);
	};
}
