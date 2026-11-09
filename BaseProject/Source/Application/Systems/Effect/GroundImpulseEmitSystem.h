#pragma once

namespace Engine::ECS { class World; }

namespace App::System
{
	// GroundImpulseEmitterComponent の衝撃を、出している間だけ
	// 経過時間を進めながら毎フレームグラウンドフィールドへ積むシステム(テスト用)
	class GroundImpulseEmitSystem
	{
	public:

		static void Init(Engine::ECS::World& a_world);
	};
}
