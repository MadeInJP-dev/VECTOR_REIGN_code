#pragma once

#include "Application/ECS/ISystem/APPISystem.h"

namespace App::System
{
	// アニメーションしないモデルを描画へ積む(ラスタライズと、RayTag を持つものはレイトレのワールドへ)。
	// アニメーションするモデルは AnimatedModelDrawSystem
	class ModelDrawSystem : public App::ECS::APPISystem
	{
	public:
		void Init(App::ECS::APPWorld& a_world) override;
	};
}
