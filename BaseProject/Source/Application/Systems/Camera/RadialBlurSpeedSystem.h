#pragma once

#include "Engine/ECS/System/ISystem.h"

namespace App::System
{
	// 自機の速さ(TPSCameraStateComponent::currentSpeed01)から、
	// ラジアルブラーの引きずり量を作るシステム。
	// 画角の広がり(TPSSystem が fovBoost を書く)と同じ元から効かせて足並みを揃える。
	class RadialBlurSpeedSystem : public Engine::ECS::ISystem
	{
	public:

		void Init(Engine::ECS::World& a_world) override;
	};
}
