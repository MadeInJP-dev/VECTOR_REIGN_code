#pragma once

namespace Engine::ECS { class World; }

namespace App::System
{
	// 球コライダーのテスト用システム
	// 球をコリジョンワールドから押し出し、結果をデバッグワイヤーで表示する
	class SphereCollisionSystem
	{
	public:

		static void Init(Engine::ECS::World& a_world);
	};
}
