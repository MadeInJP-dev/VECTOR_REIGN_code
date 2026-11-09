#pragma once

namespace Engine::ECS { class World; }

namespace App::System
{
	// AlignToVelocityComponent を持つもの(細長い弾・ミサイル)の向きを、進む向きへ合わせるシステム。
	class AlignToVelocitySystem
	{
	public:

		static void Init(Engine::ECS::World& a_world);
	};
}
