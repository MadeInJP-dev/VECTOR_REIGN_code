#pragma once

#include "Engine/ECS/System/ISystem.h"

namespace App::System
{
	// ボイドボスの小隊長の狙われる点(AimPointComponent)を、率いる群れの中心に近いボイドへ合わせる
	class PlatoonAimPointSystem : public Engine::ECS::ISystem
	{
	public:
		void Init(Engine::ECS::World& a_world) override;
	};
}
