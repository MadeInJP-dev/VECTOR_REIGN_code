#pragma once

#include "Engine/ECS/System/ISystem.h"

namespace App::System
{
	// 受けたヒットぶん体力を減らし、0 になったら自分を消すシステム。
	class HealthSystem : public Engine::ECS::ISystem
	{
	public:

		void Init(Engine::ECS::World& a_world) override;
	};
}
