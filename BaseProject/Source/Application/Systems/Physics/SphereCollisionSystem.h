#pragma once

#include "Engine/ECS/System/ISystem.h"

namespace App::System
{
	// 球コライダーのテスト用システム
	// 球をコリジョンワールドから押し出し、結果をデバッグワイヤーで表示する
	class SphereCollisionSystem : public Engine::ECS::ISystem
	{
	public:

		void Init(Engine::ECS::World& a_world) override;
	};
}
