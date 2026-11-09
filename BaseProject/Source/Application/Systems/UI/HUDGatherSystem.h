#pragma once

#include "Engine/ECS/System/ISystem.h"

namespace App::System
{
	// HUD が読む値を集めて PlayerHUDResource へ書き込むシステム。
	class HUDGatherSystem : public Engine::ECS::ISystem
	{
	public:

		void Init(Engine::ECS::World& a_world) override;
	};
}
