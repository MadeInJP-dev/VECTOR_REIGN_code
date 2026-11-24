#pragma once

namespace Engine::ECS { class World; }

namespace App::System
{
	/// <summary>
	/// 地面の近くを速く動く機体(GroundDustEmitterComponent)から真下へレイを打ち、
	/// 地表へ砂埃を炊くシステム。ワームの体が炊く砂埃(BoidGroundEffectSystem)と同じ作り
	/// </summary>
	class GroundDustEmitterSystem
	{
	public:

		static void Init(Engine::ECS::World& a_world);
	};
}
