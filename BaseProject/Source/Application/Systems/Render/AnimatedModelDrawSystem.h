#pragma once

namespace Engine::ECS { class World; }

namespace App::System
{
	// アニメーションするモデルを描画へ積む(GPU スキニング・ラスタライズと、RayTag を持つものはレイトレのワールドへ)。
	// アニメーションしないモデルは ModelDrawSystem
	class AnimatedModelDrawSystem
	{
	public:
		static void Init(Engine::ECS::World& a_world);
	};
}
