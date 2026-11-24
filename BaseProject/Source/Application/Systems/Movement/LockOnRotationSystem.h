#pragma once

namespace Engine::ECS { class World; }

namespace App::System
{
	/// <summary>
	/// プレイヤー専用の旋回システム。
	/// 撃っているか(ActionIntentComponent)を見て、進行方向を向くか狙い方向を向くかを切り替える。
	/// </summary>
	class LockOnRotationSystem
	{
	public:

		static void Init(Engine::ECS::World& a_world);
	};
}
