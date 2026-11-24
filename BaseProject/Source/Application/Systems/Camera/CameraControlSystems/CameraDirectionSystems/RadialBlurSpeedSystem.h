#pragma once

namespace Engine::ECS { class World; }

namespace App::System
{
	/// <summary>
	/// 自機の速さ(TPSCameraStateComponent::currentSpeed01)から、
	/// ラジアルブラーの引きずり量を作るシステム。
	/// 画角の広がり(TPSSystem が fovBoost を書く)と同じ元から効かせて足並みを揃える。
	/// </summary>
	class RadialBlurSpeedSystem
	{
	public:

		static void Init(Engine::ECS::World& a_world);
	};
}
