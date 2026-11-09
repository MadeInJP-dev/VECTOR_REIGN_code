#pragma once

namespace Engine::ECS { class World; }

namespace App::System
{
	// 生成された HealthComponent の現在体力を最大体力で満たすシステム。
	class HealthFixupSystem
	{
	public:

		static void Init(Engine::ECS::World& a_world);
	};
}
