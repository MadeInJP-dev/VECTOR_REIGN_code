#pragma once

namespace Engine::ECS { class World; }

namespace App::System
{
	/// <summary>
	/// GroundImpulseEmitterComponent の衝撃を、出している間だけ
	/// 経過時間を進めながら毎フレームグラウンドフィールドへ積むシステム(テスト用)
	/// </summary>
	class GroundImpulseEmitSystem
	{
	public:

		static void Init(Engine::ECS::World& a_world);
	};
}
