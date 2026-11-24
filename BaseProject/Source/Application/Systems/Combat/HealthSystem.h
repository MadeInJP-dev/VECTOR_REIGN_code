#pragma once

namespace Engine::ECS { class World; }

namespace App::System
{
	// 受けたヒットぶん体力を減らし、0 になったら自分を消すシステム。
	class HealthSystem
	{
	public:

		static void Init(Engine::ECS::World& a_world);
	};
}
