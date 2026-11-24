#pragma once

namespace Engine::ECS { class World; }

namespace App::System
{
	/// <summary>
	/// HomingComponent を持つ投射物を、狙う相手(targetEntity)へ向けて曲げるシステム。
	/// 速度の「大きさ」は変えず、向きだけを turnSpeed の範囲で回す。
	/// </summary>
	class HomingSystem
	{
	public:

		static void Init(Engine::ECS::World& a_world);
	};
}
