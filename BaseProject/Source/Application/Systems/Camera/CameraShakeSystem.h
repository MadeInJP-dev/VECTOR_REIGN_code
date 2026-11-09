#pragma once

#include "Engine/ECS/System/ISystem.h"

namespace App::System
{
	// CameraShakeResource の依頼(撃った反動など)を減らしながら、
	// メインカメラへ掛ける揺れの行列を作るシステム。掛けるのは CameraSubmitSystem
	class CameraShakeSystem : public Engine::ECS::ISystem
	{
	public:

		void Init(Engine::ECS::World& a_world) override;
	};
}
