#pragma once

namespace Engine::ECS { class World; }

namespace App::System
{
	// 死亡モーション(SimpleDeathMotionComponent)を動かすシステム。
	// 死んだら爆発して、黒くなりながら回って落ち、地面で爆発して消える
	class SimpleDeathMotionSystem
	{
	public:
		static void Init(Engine::ECS::World& a_world);
	};
}
