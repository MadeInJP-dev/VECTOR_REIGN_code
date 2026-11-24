#pragma once

namespace Engine::ECS { class World; }

namespace App::System
{
	/// <summary>
	/// MovementParamsComponent を持つエンティティの速度を加速度/減速度で目標速度へ追従させ、
	/// その実速度で座標を進めるシステム。
	/// MovementParamsComponent を持たないエンティティは PositionIntegrationSystem 側が処理する
	/// </summary>
	class MovementIntegrationSystem
	{
	public:

		static void Init(Engine::ECS::World& a_world);
	};
}
