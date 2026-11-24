#pragma once

namespace Engine::ECS { class World; }

namespace App::System
{
	/// <summary>
	/// 当たった弾(CollisionEvent)のうち ExplosionDamageComponent を持つものが、
	/// 当たった位置を中心に範囲ダメージをヒットとして積むシステム。
	/// </summary>
	class ExplosionDamageSystem
	{
	public:

		static void Init(Engine::ECS::World& a_world);
	};
}
