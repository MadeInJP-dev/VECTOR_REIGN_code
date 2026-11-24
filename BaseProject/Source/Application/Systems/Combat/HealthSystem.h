#pragma once

namespace Engine::ECS { class World; }

namespace App::System
{
	/// <summary>受けたヒットぶん体力を減らし、0 になったら自分を消すシステム。</summary>
	class HealthSystem
	{
	public:

		static void Init(Engine::ECS::World& a_world);
	};
}
