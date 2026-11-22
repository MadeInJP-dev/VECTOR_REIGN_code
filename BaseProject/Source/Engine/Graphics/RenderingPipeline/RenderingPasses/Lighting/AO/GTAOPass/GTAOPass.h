#pragma once

#include "Engine/Graphics/RenderingPipeline/Core/Pass/Pass.h"

namespace Engine::Graphics::Pipeline
{
	//======================================================================================
	// GTAO の調整値
	//
	// ※ HLSL 側(Asset/Shader/Common/RootParameters/GTAOOptionData.hlsli)と並びを合わせること
	//======================================================================================
	struct GTAOOptionCB
	{
		float radius = 1.0f;			// 遮蔽を探す半径(ビュー空間の長さ)
		float radiusMaxPx = 128.0f;		// 画面上での半径の上限(ピクセル)
		float falloffRange = 0.5f;		// 半径の端で遮蔽を弱めていく幅(radius に対する割合 0〜1)
		float thickness = 0.5f;			// 物の厚みの見込み

		uint32_t sliceCount = 2;		// 1 ピクセルあたりのスライス(方向)の数
		uint32_t stepCount = 8;			// 1 スライスの片側あたりの歩数
		float intensity = 1.0f;			// 仕上げの強さ
		uint32_t frameIndex = 0;		// フレームごとに変える乱数の種(パスが毎フレーム詰める)
	};

	//======================================================================================
	// GTAOPass
	//
	// 深度と法線から環境光の遮蔽(GTAO)を求める。
	// 出力は 1 = 遮蔽なし / 0 = 完全に遮蔽 の1成分で、DeferredLightingPass の AO 入力へ繋ぐ
	//======================================================================================
	class GTAOPass : public Pass
	{
	public:
		~GTAOPass() override = default;

		void SetupSlots() override;

		void Compile(const PassContext& a_context) override;
		void Update(const PassContext& a_context) override;


		void Archive(Engine::Persistence::Archive& a_arch) override;

		// 編集対象の値 : エディターはここだけを触る。
		// 実体は下の m_cb で、シェーダーへはそのまま送られる
		using Params = GTAOOptionCB;

		/// <summary>エディターで書き換える調整値を返す</summary>
		Params& RefParams() { return m_cb; }

	private:

		// ルートパラメータの番号 : シェーダー(GTAOCS)の並びと合わせる
		static constexpr int ROOT_CAMERA_CB = 0;
		static constexpr int ROOT_OPTION_CB = 1;
		static constexpr int ROOT_INPUT_SRV = 2;
		static constexpr int ROOT_OUTPUT_UAV = 3;

		// シェーダーへ送る調整値
		GTAOOptionCB m_cb = {};
	};
}
