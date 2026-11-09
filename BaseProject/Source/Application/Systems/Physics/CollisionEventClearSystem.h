#pragma once

#include "Engine/ECS/System/ISystem.h"

namespace App::System
{
	// 毎フレーム先頭で CollisionEvent をクリア(other=INVALID)するシステム。
	// 「産む前に前フレーム分を消す」ため PreUpdate に置く。
	class CollisionEventClearSystem : public Engine::ECS::ISystem
	{
	public:

		void Init(Engine::ECS::World& a_world) override;
	};
}
