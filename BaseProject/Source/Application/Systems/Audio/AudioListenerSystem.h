#pragma once

#include "Engine/ECS/System/ISystem.h"

namespace App::System
{
	// AudioListenerComponent を持つエンティティ(プレイヤー)の位置・向きを
	// 毎フレーム AudioManager へ送るシステム。
	class AudioListenerSystem : public Engine::ECS::ISystem
	{
	public:

		void Init(Engine::ECS::World& a_world) override;
	};
}
