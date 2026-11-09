#pragma once

namespace Engine::ECS { class World; }

namespace App::System
{
	class GUIDFixupSystem
	{
	public:


		static void Init(Engine::ECS::World& a_world);
	};
}