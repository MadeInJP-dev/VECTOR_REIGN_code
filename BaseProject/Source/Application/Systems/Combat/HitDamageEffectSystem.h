#pragma once

#include "Engine/ECS/System/ISystem.h"

namespace App::System
{
	// 被弾(体力が減った)を見て画面効果の強さを動かし、DamageEffectPass へ送るシステム
	class HitDamageEffectSystem : public Engine::ECS::ISystem
	{
	public:

		void Init(Engine::ECS::World& a_world) override;
	};
}
