#pragma once

namespace Engine::Graphics
{
	//==========================================================================================
	// モデルの積み込み(DrawSubmitter::SubmitModel)の区間ごとの時間
	//
	// 1体ごとに通る処理なので、時計(steady_clock)ではなく CPU のタイムスタンプカウンター
	// (__rdtsc)の差を足し込む。ms へ直すのは読む側(計測の前後で時計とカウンターを両方取って割る)。
	// 計測を有効にしたときだけ数える(DrawSubmitter::SetTimingEnabled)。止めている間は分岐1つぶんしか掛からない
	//==========================================================================================

	// 区間
	enum class ESubmitSection : uint8_t
	{
		ModelLookup,	// モデルを引く(ResourceManager::Get)と LOD の球
		FetchResources,	// 描画コマンドからメッシュ・マテリアルを引く
		Transform,		// ノードの行列を掛ける・PSO のキーを組む・LOD の表を積む
		PSORequest,		// パスごとに PSO を引く(パスの数だけ)
		Material,		// マテリアルの値を作る(テクスチャの SRV 番号を引く。パスをまたいで1回)
		InstanceData,	// 行列を転置し、マテリアルとインスタンスデータを積む(パスをまたいで1回)
		AddItem,		// 描画アイテムを組んで積む(パスの数だけ)
		Num
	};

	/// <summary>積算値</summary>
	struct SubmitTiming
	{
		std::array<uint64_t, static_cast<size_t>(ESubmitSection::Num)> ticks = {};	// 区間ごとのカウンターの差の合計
		uint64_t modelCount = 0;	// SubmitModel を通った数
		uint64_t itemCount = 0;		// 積んだ描画アイテムの数
	};
}
