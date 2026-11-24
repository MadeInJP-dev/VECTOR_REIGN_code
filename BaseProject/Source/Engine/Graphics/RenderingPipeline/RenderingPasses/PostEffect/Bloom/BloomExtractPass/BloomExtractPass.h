#pragma once

#include "Engine/Graphics/RenderingPipeline/Core/Pass/Pass.h"
#include "Engine/Graphics/RenderingPipeline/RenderingPasses/PostEffect/Bloom/BloomOptionData.h"

namespace Engine::Graphics::Pipeline
{
	//======================================================================================
	// BloomExtractPass
	//
	// 入力から高輝度の部分だけを抜き出す。ブルームの1段目。
	//
	// 調整値はこのパスのメンバ(パイプラインごとに変えられるように)
	//======================================================================================
	class BloomExtractPass final : public Pass
	{
	public:
		~BloomExtractPass() override = default;

		void SetupSlots() override;

		void Compile(const PassContext& a_context) override;
		void Update(const PassContext& a_context) override;


		void Archive(Engine::Persistence::Archive& a_arch) override;

		// 編集対象の値 : エディターはここだけを触る。
		// 実体は下の m_cb で、シェーダーへはそのまま送られる
		using Params = BloomOptionCB;
		Params& RefParams() { return m_cb; }

	private:

		BloomOptionCB m_cb = { 1.0f, 0.5f, 1.0f, 1 };
	};
}
