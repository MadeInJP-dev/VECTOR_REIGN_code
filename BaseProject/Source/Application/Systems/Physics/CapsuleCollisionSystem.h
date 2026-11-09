#pragma once

#include "Engine/ECS/System/ISystem.h"

namespace App::System
{
	// カプセルコライダーのテスト用システム
	// カプセルをコリジョンワールドに問い合わせ、結果をデバッグワイヤーで表示する
	class CapsuleCollisionSystem : public Engine::ECS::ISystem
	{
	public:

		void Init(Engine::ECS::World& a_world) override;
	};
}
