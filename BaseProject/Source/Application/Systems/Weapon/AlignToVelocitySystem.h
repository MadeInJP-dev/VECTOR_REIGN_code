#pragma once

#include "Engine/ECS/System/ISystem.h"

namespace App::System
{
	// AlignToVelocityComponent を持つもの(細長い弾・ミサイル)の向きを、進む向きへ合わせるシステム。
	class AlignToVelocitySystem : public Engine::ECS::ISystem
	{
	public:

		void Init(Engine::ECS::World& a_world) override;
	};
}
