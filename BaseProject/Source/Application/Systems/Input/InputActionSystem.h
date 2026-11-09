#pragma once

namespace Engine::ECS { class World; }

namespace App::System
{
	class InputActionSystem
	{
	public:

		static void Init(Engine::ECS::World& a_world);
	};
}