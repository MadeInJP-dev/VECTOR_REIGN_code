#pragma once

namespace Engine::ECS { class World; }

namespace App::System
{
	/// <summary>
	/// 近距離型の敵の「足を止めて撃つ / 撃たずに動き直す」を交互に回すシステム。
	/// 攻撃圏の内側でだけ働き、移動入力と発射入力の両方をこのシステムが持つ。
	/// </summary>
	class CloseCombatIntentSystem
	{
	public:

		static void Init(Engine::ECS::World& a_world);
	};
}
