#pragma once

#include "Application/ECS/ISystem/APPISystem.h"

namespace App::System
{
	// アニメーションするモデルを描画へ積む(GPU スキニング・ラスタライズと、RayTag を持つものはレイトレのワールドへ)。
	// アニメーションしないモデルは ModelDrawSystem
	class AnimatedModelDrawSystem : public App::ECS::APPISystem
	{
	public:
		void Init(App::ECS::APPWorld& a_world) override;
	};
}
