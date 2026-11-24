#pragma once

namespace Engine::ECS { class World; }

namespace App::System
{
	/// <summary>プレイヤーの手持ちの武器が撃ったとき、反動(WeaponRecoilComponent)をカメラの揺れへ足すシステム</summary>
	class WeaponRecoilSystem
	{
	public:

		static void Init(Engine::ECS::World& a_world);
	};
}
