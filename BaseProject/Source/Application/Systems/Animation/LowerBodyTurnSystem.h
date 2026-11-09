#pragma once

namespace Engine::ECS { class World; }

namespace App::System
{
	// 腰から下だけを進行方向へ向ける(戦車のような脚と上半身の分離)
	class LowerBodyTurnSystem
	{
	public:

		static void Init(Engine::ECS::World& a_world);
	};
}
