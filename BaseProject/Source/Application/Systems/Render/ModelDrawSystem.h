#pragma once

#include "Engine/ECS/System/ISystem.h"

namespace App::System
{
	// アニメーションしないモデルを描画へ積む(ラスタライズと、RayTag を持つものはレイトレのワールドへ)。
	// アニメーションするモデルは AnimatedModelDrawSystem
	class ModelDrawSystem : public Engine::ECS::ISystem
	{
	public:
		void Init(Engine::ECS::World& a_world) override;
	};
}
