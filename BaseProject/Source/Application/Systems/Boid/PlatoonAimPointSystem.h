#pragma once

namespace Engine::ECS { class World; }

namespace App::System
{
	/// <summary>ボイドボスの小隊長の狙われる点(AimPointComponent)を、率いる群れの中心に近いボイドへ合わせる</summary>
	class PlatoonAimPointSystem
	{
	public:
		static void Init(Engine::ECS::World& a_world);
	};
}
