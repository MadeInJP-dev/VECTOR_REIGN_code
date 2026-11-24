#pragma once

namespace Engine::ECS { class World; }

namespace App::System
{
	/// <summary>
	/// 死亡状態(HealthComponent.isDead)の面倒を見るシステム。
	/// 死んでいるあいだ入力/AIを止め、指定秒たったら解放予約する。
	/// </summary>
	class DeathStateSystem
	{
	public:

		static void Init(Engine::ECS::World& a_world);
	};
}
