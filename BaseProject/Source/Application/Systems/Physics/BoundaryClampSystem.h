#pragma once

#include "Engine/ECS/System/ISystem.h"

namespace App::System
{
	// プレイヤーを行ける範囲(BoundaryResource)の内側へ押し戻す。
	// 当たり判定は使わず、範囲の比較だけで挟む
	class BoundaryClampSystem : public Engine::ECS::ISystem
	{
	public:

		void Init(Engine::ECS::World& a_world) override;
	};
}
