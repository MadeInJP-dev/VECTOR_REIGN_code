#pragma once

#include "Engine/ECS/System/ISystem.h"

namespace App::System
{
	class ApplyEmissiveOverrideSystem : public Engine::ECS::ISystem
	{
	public:

		void Init(Engine::ECS::World& a_world) override;
	};
}
