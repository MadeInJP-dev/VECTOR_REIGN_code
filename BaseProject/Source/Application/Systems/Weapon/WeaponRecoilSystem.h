#pragma once

#include "Application/ECS/ISystem/APPISystem.h"

namespace App::System
{
	// プレイヤーの手持ちの武器が撃ったとき、反動(WeaponRecoilComponent)をカメラの揺れへ足すシステム
	class WeaponRecoilSystem : public App::ECS::APPISystem
	{
	public:

		void Init(App::ECS::APPWorld& a_world) override;
	};
}
