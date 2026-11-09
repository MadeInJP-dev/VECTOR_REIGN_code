#pragma once

namespace Engine::ECS { class World; }

namespace App::System
{
	// 撃った手持ちの武器から、WeaponStateComponent の弾を出すシステム(旧 GunProjectileSpawnSystem)
	class WeaponProjectileSpawnSystem
	{
	public:
		static void Init(Engine::ECS::World& a_world);
	};
}
