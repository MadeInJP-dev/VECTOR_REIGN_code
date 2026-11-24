#pragma once

#include "Engine/Graphics/RenderingPipeline/Core/Pass/Pass.h"

namespace Engine::Graphics::Pipeline
{
	//======================================================================================
	// GBufferPass
	//
	// 不透明モデルをGBufferへ描くパス。
	//
	// ZPre の深度(PreDepth)を受けているときは、深度を書かずに EQUAL で描く。
	// 単体で置かれたときは自分で深度を書く(LESS_EQUAL)。
	//
	// どのモデルが流れてくるかはマテリアルの透明モードで決まる。
	// シェーディングモデルは見ない
	//======================================================================================
	class GBufferPass : public Pass
	{
	public:
		~GBufferPass() override = default;

		// シェーディングモデル表はこの名前で引く(表示名とは別)
		const char* GetShadingPassName() const override { return "GBuffer"; }

		void SetupSlots() override;
		void OnLinksResolved() override;

		void Compile(const PassContext& a_context) override;
		void Update(const PassContext& a_context) override;


		void Archive(Engine::Persistence::Archive& a_arch) override;

	private:

		// ルートシグネチャ : PSOマネージャーから引いたハンドルを持つ
		Handle<ID3D12RootSignature> m_rootSigHandle = {};
	};
}
