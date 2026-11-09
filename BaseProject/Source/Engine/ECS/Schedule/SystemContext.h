#pragma once

namespace Engine
{
	struct EngineServices;
}

namespace Engine::ECS
{
	class World;

	/// <summary>
	/// システム関数の引数に渡す構造体
	/// 主にシステム内で参照される、使われるデータを共通で送るためのもの
	///
	/// システムのラムダはこれ以外の状態を持たない(無捕獲)こと。
	/// 捕獲するとシーンをまたいで状態が残り、追いにくい不具合になる。
	/// </summary>
	struct SystemContext
	{
		World*			pWorld		= nullptr;		// ワールドの参照
		EngineServices* pServices	= nullptr;		// アプリ寿命
		float			dt			= 0.0f;			// デルタタイム
	};
}
