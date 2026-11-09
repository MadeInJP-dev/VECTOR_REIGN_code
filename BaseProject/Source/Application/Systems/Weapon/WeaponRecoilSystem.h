#pragma once

#include "Engine/ECS/System/ISystem.h"

namespace App::System
{
	// プレイヤーの手持ちの武器が撃ったとき、反動(WeaponRecoilComponent)をカメラの揺れへ足すシステム
	class WeaponRecoilSystem : public Engine::ECS::ISystem
	{
	public:

		void Init(Engine::ECS::World& a_world) override;
	};
}
