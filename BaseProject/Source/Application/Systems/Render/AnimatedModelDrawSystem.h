#pragma once

#include "Engine/ECS/System/ISystem.h"

namespace App::System
{
	// アニメーションするモデルを描画へ積む(GPU スキニング・ラスタライズと、RayTag を持つものはレイトレのワールドへ)。
	// アニメーションしないモデルは ModelDrawSystem
	class AnimatedModelDrawSystem : public Engine::ECS::ISystem
	{
	public:
		void Init(Engine::ECS::World& a_world) override;
	};
}
