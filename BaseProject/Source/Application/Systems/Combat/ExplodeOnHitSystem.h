#pragma once

namespace Engine::ECS { class World; }

namespace App::System
{
	/// <summary>
	/// CollisionEvent がヒットしているエンティティのうち ExplodeOnHitComponent を持つものが、
	/// 当たった位置に爆発/エフェクトプレハブを生成し、必要なら自分を消すシステム。
	/// </summary>
	class ExplodeOnHitSystem
	{
	public:

		static void Init(Engine::ECS::World& a_world);
	};
}
