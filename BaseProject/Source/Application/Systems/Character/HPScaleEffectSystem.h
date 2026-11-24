#pragma once

namespace Engine::ECS { class World; }

namespace App::System
{
	/// <summary>体力の残りに応じて、モデルのノードの位置から火花・雷・黒煙を出すシステム</summary>
	class HPScaleEffectSystem
	{
	public:

		static void Init(Engine::ECS::World& a_world);
	};
}
