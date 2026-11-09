#pragma once

#include "Engine/ECS/System/ISystem.h"

namespace App::System
{
	// 撃った手持ちの武器から、WeaponStateComponent の弾を出すシステム(旧 GunProjectileSpawnSystem)
	class WeaponProjectileSpawnSystem : public Engine::ECS::ISystem
	{
	public:
		void Init(Engine::ECS::World& a_world) override;
	};
}
