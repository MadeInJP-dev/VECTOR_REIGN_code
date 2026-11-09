#pragma once

namespace Engine::ECS { class World; }

namespace App::System
{
	// クリップで組んだポーズの上から、決まった構えを足す(StancePoseComponent)
	class StancePoseSystem
	{
	public:

		static void Init(Engine::ECS::World& a_world);
	};
}
