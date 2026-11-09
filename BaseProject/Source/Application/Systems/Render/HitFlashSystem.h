#pragma once

#include "Engine/ECS/System/ISystem.h"

namespace App::System
{
	// 体力が減ったモデルを一瞬白く光らせる(HitFlashComponent → ModelComponent::flashEmissive)システム
	class HitFlashSystem : public Engine::ECS::ISystem
	{
	public:

		void Init(Engine::ECS::World& a_world) override;
	};
}
