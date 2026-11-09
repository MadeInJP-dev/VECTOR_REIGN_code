#pragma once

#include "Engine/ECS/System/ISystem.h"

namespace App::System
{
	// クリップで組んだポーズの上から、決まった構えを足す(StancePoseComponent)
	class StancePoseSystem : public Engine::ECS::ISystem
	{
	public:

		void Init(Engine::ECS::World& a_world) override;
	};
}
