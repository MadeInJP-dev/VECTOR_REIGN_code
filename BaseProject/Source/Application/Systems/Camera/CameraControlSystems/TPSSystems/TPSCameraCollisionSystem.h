#pragma once

namespace Engine::ECS { class World; }

namespace App::System
{
	/// <summary>TPSカメラの位置を地形に合わせて直し、手前の地形と自機のフェードの依頼を書くシステム</summary>
	class TPSCameraCollisionSystem
	{
	public:

		static void Init(Engine::ECS::World& a_world);
	};
}
