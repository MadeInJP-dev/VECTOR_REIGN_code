#pragma once

#include "Application/ECS/ISystem/APPISystem.h"

namespace App::System
{
	// 体力が減ったモデルを一瞬白く光らせる(HitFlashComponent → ModelComponent::flashEmissive)システム
	class HitFlashSystem : public App::ECS::APPISystem
	{
	public:

		void Init(App::ECS::APPWorld& a_world) override;
	};
}
