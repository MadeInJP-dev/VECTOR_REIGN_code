#pragma once

#include "Engine/ECS/System/ISystem.h"

namespace App::System
{
	// 体力の残りに応じて、モデルのノードの位置から火花・雷・黒煙を出すシステム
	class HPScaleEffectSystem : public Engine::ECS::ISystem
	{
	public:

		void Init(Engine::ECS::World& a_world) override;
	};
}
