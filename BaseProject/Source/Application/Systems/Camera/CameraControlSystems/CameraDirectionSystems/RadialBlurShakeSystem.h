#pragma once

namespace Engine::ECS { class World; }

namespace App::System
{
	/// <summary>
	/// RadialBlurShakeResource の依頼(ボスの咆哮など)から、
	/// カメラのラジアルブラーへ震え(引きずり量の揺れと中心のずれ)を足すシステム。
	/// 速度ぶん(RadialBlurSpeedSystem)とは別に持ち、送るときに CameraSubmitSystem が足し合わせる。
	/// </summary>
	class RadialBlurShakeSystem
	{
	public:

		static void Init(Engine::ECS::World& a_world);
	};
}
