#pragma once

namespace Engine::ECS { class World; }

namespace App::System
{
	/// <summary>死亡モーション(SimpleDeathMotionComponent)へ移るボイドを、群れから外すシステム</summary>
	class BoidDeathLeaveSystem
	{
	public:
		static void Init(Engine::ECS::World& a_world);
	};
}
