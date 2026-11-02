#pragma once

#include "Application/ECS/ISystem/APPISystem.h"

namespace App::System
{
	// 死亡モーション(DeathMotionComponent)を動かすシステム。
	// 死んだらモデルを消して、部位のプレハブの子をばらばらに吹き飛ばす
	class DeathMotionSystem : public App::ECS::APPISystem
	{
	public:
		void Init(App::ECS::APPWorld& a_world) override;
	};
}
