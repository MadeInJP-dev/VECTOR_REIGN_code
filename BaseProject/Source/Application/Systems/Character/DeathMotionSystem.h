#pragma once

#include "Engine/ECS/System/ISystem.h"

namespace App::System
{
	// 死亡モーション(DeathMotionComponent)を動かすシステム。
	// 死んだらモデルを消して、部位のプレハブの子をばらばらに吹き飛ばす
	class DeathMotionSystem : public Engine::ECS::ISystem
	{
	public:
		void Init(Engine::ECS::World& a_world) override;
	};
}
