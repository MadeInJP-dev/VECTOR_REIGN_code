#pragma once

namespace Engine::ECS { class World; }

namespace App::System
{
	/// <summary>
	/// 毎フレーム先頭で CollisionEvent をクリア(other=INVALID)するシステム。
	/// 「産む前に前フレーム分を消す」ため PreUpdate に置く。
	/// </summary>
	class CollisionEventClearSystem
	{
	public:

		static void Init(Engine::ECS::World& a_world);
	};
}
