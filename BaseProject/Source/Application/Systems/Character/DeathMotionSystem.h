#pragma once

namespace Engine::ECS { class World; }

namespace App::System
{
	/// <summary>
	/// 死亡モーション(DeathMotionComponent)を動かすシステム。
	/// 死んだらモデルを消して、部位のプレハブの子をばらばらに吹き飛ばす
	/// </summary>
	class DeathMotionSystem
	{
	public:
		static void Init(Engine::ECS::World& a_world);
	};
}
