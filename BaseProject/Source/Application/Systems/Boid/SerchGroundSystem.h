#pragma once

#include "Engine/ECS/System/ISystem.h"

namespace App::System
{
	class SerchGroundSystem : public Engine::ECS::ISystem
	{
	public:
		void Init(Engine::ECS::World& a_world) override;
	};
}
