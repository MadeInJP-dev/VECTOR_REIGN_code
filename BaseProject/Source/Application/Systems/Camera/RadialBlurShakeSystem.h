#pragma once

#include "Engine/ECS/System/ISystem.h"

namespace App::System
{
	// RadialBlurShakeResource の依頼(ボスの咆哮など)から、
	// カメラのラジアルブラーへ震え(引きずり量の揺れと中心のずれ)を足すシステム。
	// 速度ぶん(RadialBlurSpeedSystem)とは別に持ち、送るときに CameraSubmitSystem が足し合わせる。
	class RadialBlurShakeSystem : public Engine::ECS::ISystem
	{
	public:

		void Init(Engine::ECS::World& a_world) override;
	};
}
