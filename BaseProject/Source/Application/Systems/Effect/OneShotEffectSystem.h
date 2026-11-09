#pragma once

#include "Engine/ECS/System/ISystem.h"

namespace App::System
{
	// 単発エフェクトのイベント(OneShotEffectEventResource)を、まとめてエンティティとして出すシステム
	class OneShotEffectSystem : public Engine::ECS::ISystem
	{
	public:
		void Init(Engine::ECS::World& a_world) override;
	};
}
