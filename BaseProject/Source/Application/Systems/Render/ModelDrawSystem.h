#pragma once

namespace Engine::ECS { class World; }

namespace App::System
{
	// アニメーションしないモデルを描画へ積む(ラスタライズと、RayTag を持つものはレイトレのワールドへ)。
	// アニメーションするモデルは AnimatedModelDrawSystem
	class ModelDrawSystem
	{
	public:
		static void Init(Engine::ECS::World& a_world);
	};
}
