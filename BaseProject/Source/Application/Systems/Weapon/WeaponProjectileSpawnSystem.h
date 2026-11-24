#pragma once

namespace Engine::ECS { class World; }

namespace App::System
{
	/// <summary>撃った手持ちの武器から、WeaponStateComponent の弾を出すシステム</summary>
	class WeaponProjectileSpawnSystem
	{
	public:
		static void Init(Engine::ECS::World& a_world);
	};
}
