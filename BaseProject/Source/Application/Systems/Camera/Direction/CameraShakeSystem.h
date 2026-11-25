#pragma once

namespace Engine::ECS { class World; }

namespace App::System
{
	/// <summary>
	/// CameraShakeResource の依頼(撃った反動など)を減らしながら、
	/// メインカメラへ掛ける揺れの行列を作るシステム。掛けるのは CameraSubmitSystem
	/// </summary>
	class CameraShakeSystem
	{
	public:

		static void Init(Engine::ECS::World& a_world);
	};
}
