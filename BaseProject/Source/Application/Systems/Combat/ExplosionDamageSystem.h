#pragma once

#include "Engine/ECS/System/ISystem.h"

namespace App::System
{
	// 当たった弾(CollisionEvent)のうち ExplosionDamageComponent を持つものが、
	// 当たった位置を中心に範囲ダメージをヒットとして積むシステム。
	class ExplosionDamageSystem : public Engine::ECS::ISystem
	{
	public:

		void Init(Engine::ECS::World& a_world) override;
	};
}
