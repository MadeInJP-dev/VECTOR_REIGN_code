#pragma once

#include "Engine/ECS/System/ISystem.h"

namespace App::System
{
	//==========================================================================================
	// コライダーを物理空間(Jolt)へ登録する(Start)。静的も動くものも
	//
	// 動くボディの位置合わせは SyncPhysicsBodySystem(Update)。
	// 消すのは PhysicsBodyFreeSystem(Release フェーズ)
	//==========================================================================================
	class RegisterPhysicsBodySystem : public Engine::ECS::ISystem
	{
	public:

		void Init(Engine::ECS::World& a_world) override;
	};
}
