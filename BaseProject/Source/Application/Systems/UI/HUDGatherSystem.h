#pragma once

namespace Engine::ECS { class World; }

namespace App::System
{
	// HUD が読む値を集めて PlayerHUDResource へ書き込むシステム。
	class HUDGatherSystem
	{
	public:

		static void Init(Engine::ECS::World& a_world);
	};
}
