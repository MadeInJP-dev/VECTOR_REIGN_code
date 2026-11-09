#pragma once

namespace Engine::ECS { class World; }

namespace App::System
{
	class SearchPlayerSystem
	{
	public:
		static void Init(Engine::ECS::World& a_world);
	};
}
