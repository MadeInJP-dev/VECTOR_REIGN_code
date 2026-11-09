#pragma once

namespace Engine::ECS { class World; }

namespace App::System
{
	// カメラの速さ(TPSCameraStateComponent::currentSpeed01)から、
	// カメラに付けたスピードラインのエフェクトへ出す量(params[0])を書くシステム
	class SpeedLineSystem
	{
	public:

		static void Init(Engine::ECS::World& a_world);
	};
}
