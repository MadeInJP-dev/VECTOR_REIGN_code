#include "Engine/Graphics/RenderingPipeline/RenderingPasses/PostEffect/AntiAliasing/TAAPass/TAAPass.h"

#include "Engine/Graphics/Frame/RenderContext/RenderContext.h"
#include "Engine/Graphics/GraphicsEngine.h"
#include "Engine/Graphics/Frame/SceneView/CameraData.h"

namespace Engine::Graphics::Pipeline
{
	void TAAPass::SetupSlots()
	{
		// ルートパラメータ : 0=カメラCB / 1=SRVテーブル / 2=UAV
		// テーブルの並びはシェーダー側の t0..t4 と同じ順にすること
		DeclareInput("Color", EAccessType::SRV, EPassSlotType::Texture, true, 1);
		// 履歴は前フレームの結果を読むピン。
		// 実行順の辺にならないので、自分の出力へそのまま繋いで回せる
		DeclareInput(HISTORY_IN_NAME, EAccessType::SRV, EPassSlotType::Texture, true, 1, true);
		DeclareInput("Velocity", EAccessType::SRV, EPassSlotType::Texture, true, 1);
		DeclareInput("Depth", EAccessType::SRV, EPassSlotType::Texture, true, 1);
		DeclareInput("Normal", EAccessType::SRV, EPassSlotType::Texture, true, 1);

		// フレーム間で入れ替わる履歴。
		// Temporal を立てると物理を2枚持ち、書く側と読む側が毎フレーム入れ替わる
		DeclareOutput(HISTORY_OUT_NAME, "TAAHistory", DXGI_FORMAT_R16G16B16A16_FLOAT,
			EAccessType::UAV, EPassSlotType::Texture, true, 2);
	}

	void TAAPass::Compile(const PassContext& a_context)
	{
		SetupComputeShader(a_context, "Asset/Shader/Source/PostProcess/TAA/TAA.cso", "TAAShader");
	}

	void TAAPass::Update(const PassContext& a_context)
	{
		if (!a_context.pRenderContext || !a_context.pCmdList) return;
		if (!a_context.pGraphicsEngine) return;

		// カメラはエンジンの持ち物。パスの調整値ではないのでそのまま引く
		auto* _pCB = a_context.pRenderContext->BindCB();
		_pCB->BindAndAttachDataComputeRootCBV<CameraData>(
			a_context.pCmdList,
			0, 
			a_context.pGraphicsEngine->GetSceneView()->GetCameraData()
		);

		// テクスチャのバインドはグラフ側で済んでいる
		DispatchFullScreen(a_context);
	}



	void TAAPass::Archive(Engine::Persistence::Archive& a_arch)
	{
		(void)a_arch;
	}
}
