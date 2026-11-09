#pragma once

#include "Engine/ECS/System/ISystem.h"

namespace App::System
{
	// CollisionEvent がヒットしているエンティティのうち ExplodeOnHitComponent を持つものが、
	// 当たった位置に爆発/エフェクトプレハブを生成し、必要なら自分を消すシステム。
	class ExplodeOnHitSystem : public Engine::ECS::ISystem
	{
	public:

		void Init(Engine::ECS::World& a_world) override;
	};
}
