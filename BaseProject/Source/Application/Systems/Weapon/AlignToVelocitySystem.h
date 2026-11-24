#pragma once

namespace Engine::ECS { class World; }

namespace App::System
{
	/// <summary>AlignToVelocityComponent を持つもの(細長い弾・ミサイル)の向きを、進む向きへ合わせるシステム。</summary>
	class AlignToVelocitySystem
	{
	public:

		static void Init(Engine::ECS::World& a_world);
	};
}
