#pragma once

namespace Engine::ECS { class World; }

namespace App::System
{
	// 単発エフェクトのイベント(OneShotEffectEventResource)を、まとめてエンティティとして出すシステム
	class OneShotEffectSystem
	{
	public:
		static void Init(Engine::ECS::World& a_world);
	};
}
