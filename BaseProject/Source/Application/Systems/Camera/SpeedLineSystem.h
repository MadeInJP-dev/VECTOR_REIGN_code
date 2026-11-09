#pragma once

#include "Engine/ECS/System/ISystem.h"

namespace App::System
{
	// カメラの速さ(TPSCameraStateComponent::currentSpeed01)から、
	// カメラに付けたスピードラインのエフェクトへ出す量(params[0])を書くシステム
	class SpeedLineSystem : public Engine::ECS::ISystem
	{
	public:

		void Init(Engine::ECS::World& a_world) override;
	};
}
