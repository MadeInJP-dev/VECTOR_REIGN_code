#pragma once

namespace Engine::ECS { class World; }

namespace App::System
{
	/// <summary>
	/// アニメーションしないモデルを描画へ積む(ラスタライズと、RayTag を持つものはレイトレのワールドへ)。
	/// アニメーションするモデルは AnimatedModelDrawSystem
	/// </summary>
	class ModelDrawSystem
	{
	public:
		static void Init(Engine::ECS::World& a_world);
	};
}
