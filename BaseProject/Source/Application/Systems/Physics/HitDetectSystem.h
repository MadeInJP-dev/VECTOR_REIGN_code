#pragma once

namespace Engine::ECS { class World; }

namespace App::System
{
	/// <summary>
	/// 球コライダー＋CollisionEvent を持つエンティティ(弾など)が、
	/// コリジョンワールドへ VsSphere で問い合わせ、当たった相手・自分双方の
	/// CollisionEvent を埋めるシステム。
	/// </summary>
	class HitDetectSystem
	{
	public:

		static void Init(Engine::ECS::World& a_world);
	};
}
