#pragma once

#include "Engine/ECS/System/ISystem.h"

namespace App::System
{
	// 腰から下だけを進行方向へ向ける(戦車のような脚と上半身の分離)
	class LowerBodyTurnSystem : public Engine::ECS::ISystem
	{
	public:

		void Init(Engine::ECS::World& a_world) override;
	};
}
