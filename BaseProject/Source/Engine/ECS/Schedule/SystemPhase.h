#pragma once

namespace Engine::ECS
{
	// システムの種類
	enum class ESystemPhase
	{
		// 初期化
		PostDeserialize,
		Awake,
		Start,

		// 更新
		Input,
		PreUpdate,
		Update,
		Physics,
		Animation,
		Camera,
		PostUpdate,

		// 描画
		PreDraw,
		Draw,
		PostDraw,

		// 解放
		Release,

		// システム分類総数
		Num
	};
}