#pragma once

namespace Engine::ECS { class World; }

namespace App::System
{
	/// <summary>
	/// プレイヤーを行ける範囲(BoundaryResource)の内側へ押し戻す。
	/// 当たり判定は使わず、範囲の比較だけで挟む
	/// </summary>
	class BoundaryClampSystem
	{
	public:

		static void Init(Engine::ECS::World& a_world);
	};
}
