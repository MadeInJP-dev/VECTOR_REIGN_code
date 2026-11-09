#pragma once

#include "Engine/ECS/System/ISystem.h"

namespace App::System
{
	// CameraParamComponent.isDirty が立っているカメラの射影行列を作り直すシステム。
	// スピードに応じた画角の変化(TPSSystem が fovBoost を書く)を反映するために使う。
	class CameraProjUpdateSystem : public Engine::ECS::ISystem
	{
	public:

		void Init(Engine::ECS::World& a_world) override;
	};
}
