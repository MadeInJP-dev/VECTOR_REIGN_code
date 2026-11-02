#pragma once

#include "Application/ECS/ISystem/APPISystem.h"

namespace App::System
{
	// CameraShakeResource の依頼(撃った反動など)を減らしながら、
	// メインカメラへ掛ける揺れの行列を作るシステム。掛けるのは CameraSubmitSystem
	class CameraShakeSystem : public App::ECS::APPISystem
	{
	public:

		void Init(App::ECS::APPWorld& a_world) override;
	};
}
