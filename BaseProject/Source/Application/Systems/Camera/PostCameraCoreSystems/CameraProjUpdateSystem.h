#pragma once

namespace Engine::ECS { class World; }

namespace App::System
{
	/// <summary>
	/// CameraParamComponent.isDirty が立っているカメラの射影行列を作り直すシステム。
	/// スピードに応じた画角の変化(TPSSystem が fovBoost を書く)を反映するために使う。
	/// </summary>
	class CameraProjUpdateSystem
	{
	public:

		static void Init(Engine::ECS::World& a_world);
	};
}
