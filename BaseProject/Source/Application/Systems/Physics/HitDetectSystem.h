#pragma once

namespace Engine::ECS { class World; }

namespace App::System
{
	// 球コライダー＋CollisionEvent を持つエンティティ(弾など)が、
	// コリジョンワールドへ VsSphere で問い合わせ、当たった相手・自分双方の
	// CollisionEvent を埋めるシステム。
	class HitDetectSystem
	{
	public:

		static void Init(Engine::ECS::World& a_world);
	};
}
