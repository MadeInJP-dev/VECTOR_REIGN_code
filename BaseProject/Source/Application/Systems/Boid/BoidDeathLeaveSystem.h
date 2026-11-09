#pragma once

#include "Engine/ECS/System/ISystem.h"

namespace App::System
{
	// 死亡モーション(SimpleDeathMotionComponent)へ移るボイドを、群れから外すシステム
	class BoidDeathLeaveSystem : public Engine::ECS::ISystem
	{
	public:
		void Init(Engine::ECS::World& a_world) override;
	};
}
