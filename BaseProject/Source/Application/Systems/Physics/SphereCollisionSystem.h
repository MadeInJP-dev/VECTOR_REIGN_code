#pragma once

namespace Engine::ECS { class World; }

namespace App::System
{
	/// <summary>
	/// 球コライダーのテスト用システム
	/// 球をコリジョンワールドから押し出し、結果をデバッグワイヤーで表示する
	/// </summary>
	class SphereCollisionSystem
	{
	public:

		static void Init(Engine::ECS::World& a_world);
	};
}
