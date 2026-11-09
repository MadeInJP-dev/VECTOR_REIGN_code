#pragma once

namespace Engine::ECS { class World; }

namespace App::System
{
	//==========================================================================================
	// コライダーを物理空間(Jolt)へ登録する(Start)。静的も動くものも
	//
	// 動くボディの位置合わせは SyncPhysicsBodySystem(Update)。
	// 消すのは PhysicsBodyFreeSystem(Release フェーズ)
	//==========================================================================================
	class RegisterPhysicsBodySystem
	{
	public:

		static void Init(Engine::ECS::World& a_world);
	};
}
