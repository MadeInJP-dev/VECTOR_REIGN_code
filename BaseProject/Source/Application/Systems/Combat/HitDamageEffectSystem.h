#pragma once

namespace Engine::ECS { class World; }

namespace App::System
{
	// 被弾(体力が減った)を見て画面効果の強さを動かし、DamageEffectPass へ送るシステム
	class HitDamageEffectSystem
	{
	public:

		static void Init(Engine::ECS::World& a_world);
	};
}
