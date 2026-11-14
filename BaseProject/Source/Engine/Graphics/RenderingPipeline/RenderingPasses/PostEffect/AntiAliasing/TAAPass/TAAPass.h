#pragma once

#include "Engine/Graphics/RenderingPipeline/Core/Pass/Pass.h"

namespace Engine::Graphics::Pipeline
{
	//======================================================================================
	// TAA の調整値
	//
	// 止まっている画素と動いている画素で、混ぜる割合とクリップの幅を変える。
	// 混ぜる割合は「今までの全フレームの平均(1/たまった枚数)」で、ここの値はその下限。
	// 止まっている画素は箱を広げ下限を下げると、ジッターの16通りがたまって揺れのない絵になる。
	// 動いている画素は箱を狭めないと、前の位置の色が残像になる。
	// 速度(ピクセル)が staticVelocityPx 以下なら止まっている側、movingVelocityPx 以上なら
	// 動いている側の値をそのまま使い、その間はなめらかにつなぐ。
	//
	// 既定値は両側とも同じ(=速度によらず一定)。見せる画面のパイプラインだけ止まっている側を変える
	// ※ HLSL 側(Asset/Shader/Common/RootParameters/TAAOptionData.hlsli)と並びを合わせること
	//======================================================================================
	struct TAAOptionCB
	{
		float feedbackMoving = 0.1f;	// 動いている画素で今フレームを混ぜる割合の下限(たまる枚数の上限は 1/この値)
		float feedbackStatic = 0.1f;	// 止まっている画素で今フレームを混ぜる割合の下限(小さいほどたまる。1/256 まで)
		float gammaMoving = 1.0f;		// 動いている画素のクリップの幅(標準偏差の何倍か)
		float gammaStatic = 1.0f;		// 止まっている画素のクリップの幅

		float staticVelocityPx = 0.05f;	// これ以下の速度(ピクセル)は止まっているとみなす
		float movingVelocityPx = 0.5f;	// これ以上の速度(ピクセル)は動いているとみなす
		float pad0 = 0.0f;
		float pad1 = 0.0f;
	};

	//======================================================================================
	// TAAPass
	//
	// 前フレームの結果と混ぜて、ちらつきを抑える。
	//
	// 旧版は偶数フレーム用と奇数フレーム用のパスを2本登録して履歴を入れ替えていたが、
	// こちらは History 出力を Temporal にすることで1本で済ませている。
	// 入力の History は「前フレームが書いたほう」を自動で指す
	//======================================================================================
	class TAAPass : public Pass
	{
	public:
		~TAAPass() override = default;

		void SetupSlots() override;

		void Compile(const PassContext& a_context) override;
		void Update(const PassContext& a_context) override;


		void Archive(Engine::Persistence::Archive& a_arch) override;

		// 編集対象の値 : エディターはここだけを触る。
		// 実体は下の m_cb で、シェーダーへはそのまま送られる
		using Params = TAAOptionCB;
		Params& RefParams() { return m_cb; }

		// 履歴の入出力 : この2つを繋ぐことで前フレームの結果が入ってくる
		static constexpr const char* HISTORY_IN_NAME = "History";
		static constexpr const char* HISTORY_OUT_NAME = "HistoryOut";

	private:

		// シェーダーへ送る調整値
		TAAOptionCB m_cb = {};
	};
}
