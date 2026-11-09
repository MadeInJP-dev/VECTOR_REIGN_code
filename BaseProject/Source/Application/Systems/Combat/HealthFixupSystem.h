#pragma once

#include "Engine/ECS/System/ISystem.h"

namespace App::System
{
	// 生成された HealthComponent の現在体力を最大体力で満たすシステム。
	class HealthFixupSystem : public Engine::ECS::ISystem
	{
	public:

		void Init(Engine::ECS::World& a_world) override;
	};
}
