#pragma once

namespace Engine::ECS { class World; }

namespace App::System
{
	/// <summary>単発エフェクトのイベント(OneShotEffectEventResource)を、まとめてエンティティとして出すシステム</summary>
	class OneShotEffectSystem
	{
	public:
		static void Init(Engine::ECS::World& a_world);
	};
}
