#pragma once

namespace Engine::ECS { class World; }

namespace App::System
{
	// 死亡モーション(SimpleDeathMotionComponent)へ移るボイドを、群れから外すシステム
	class BoidDeathLeaveSystem
	{
	public:
		static void Init(Engine::ECS::World& a_world);
	};
}
