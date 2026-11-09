#pragma once

#include "Engine/ECS/System/ISystem.h"

namespace App::System
{
	// プレイヤー専用の旋回システム。
	// 撃っているか(ActionIntentComponent)を見て、進行方向を向くか狙い方向を向くかを切り替える。
	class LockOnRotationSystem : public Engine::ECS::ISystem
	{
	public:

		void Init(Engine::ECS::World& a_world) override;
	};
}
