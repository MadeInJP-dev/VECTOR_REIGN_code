#pragma once

#include "Application/ECS/ISystem/APPISystem.h"

namespace App::System
{
	// 体力の残りに応じて、モデルのノードの位置から火花・雷・黒煙を出すシステム
	class HPScaleEffectSystem : public App::ECS::APPISystem
	{
	public:

		void Init(App::ECS::APPWorld& a_world) override;
	};
}
