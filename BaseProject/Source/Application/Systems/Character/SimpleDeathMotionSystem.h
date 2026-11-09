#pragma once

#include "Engine/ECS/System/ISystem.h"

namespace App::System
{
	// 死亡モーション(SimpleDeathMotionComponent)を動かすシステム。
	// 死んだら爆発して、黒くなりながら回って落ち、地面で爆発して消える
	class SimpleDeathMotionSystem : public Engine::ECS::ISystem
	{
	public:
		void Init(Engine::ECS::World& a_world) override;
	};
}
