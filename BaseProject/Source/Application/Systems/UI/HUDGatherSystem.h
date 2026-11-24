#pragma once

namespace Engine::ECS { class World; }

namespace App::System
{
	/// <summary>HUD が読む値を集めて PlayerHUDResource へ書き込むシステム。</summary>
	class HUDGatherSystem
	{
	public:

		static void Init(Engine::ECS::World& a_world);
	};
}
