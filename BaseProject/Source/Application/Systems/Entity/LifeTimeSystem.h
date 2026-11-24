#pragma once

namespace Engine::ECS { class World; }

namespace App::System
{
	// LifeTimeComponent を持つエンティティの残り時間を減らし、
	// 尽きたら自分を消すシステム。弾・エフェクトなど種類を問わず面倒を見る。
	class LifeTimeSystem
	{
	public:

		static void Init(Engine::ECS::World& a_world);
	};
}
