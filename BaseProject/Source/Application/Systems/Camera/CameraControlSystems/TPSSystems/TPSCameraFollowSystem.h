#pragma once

namespace Engine::ECS { class World; }

namespace App::System
{
	/// <summary>TPSカメラの向き・引き・構図を更新し、ターゲット(自機)を追いかける位置を作るシステム</summary>
	class TPSCameraFollowSystem
	{
	public:

		static void Init(Engine::ECS::World& a_world);
	};
}
