#include "Engine/Graphics/RenderingPipeline/RenderingPasses/Lighting/AO/GTAOPass/GTAOPass.h"

#include "Engine/Graphics/GraphicsEngine.h"
#include "Engine/Graphics/Frame/RenderContext/RenderContext.h"
#include "Engine/Graphics/Frame/SceneView/CameraData.h"

namespace Engine::Graphics::Pipeline
{
	void GTAOPass::SetupSlots()
	{
		// テーブルの並びはシェーダーの t0.. と同じ順にすること
		DeclareInput("Depth", EAccessType::SRV, EPassSlotType::Texture, true, ROOT_INPUT_SRV);
		DeclareInput("Normal", EAccessType::SRV, EPassSlotType::Texture, true, ROOT_INPUT_SRV);

		// 1 = 遮蔽なし / 0 = 完全に遮蔽。毎ピクセル書くので前の中身は要らない
		DeclareOutput("AO", "GTAO", DXGI_FORMAT_R8_UNORM,
			EAccessType::UAV, EPassSlotType::Texture, false, ROOT_OUTPUT_UAV);
	}

	void GTAOPass::Compile(const PassContext& a_context)
	{
		SetupComputeShader(a_context,
			"Asset/Shader/Source/Lighting/AO/GTAOCS.cso",
			"GTAOCS");
	}

	void GTAOPass::Update(const PassContext& a_context)
	{
		RenderContext* _pCtx = a_context.pRenderContext;
		GraphicsEngine* _pGE = a_context.pGraphicsEngine;
		if (!_pCtx || !_pGE || !a_context.pCmdList) return;

		// カメラ : 深度からビュー空間の位置を戻す・法線をビュー空間へ移す
		_pCtx->BindCB()->BindAndAttachDataComputeRootCBV<CameraData>(
			a_context.pCmdList, ROOT_CAMERA_CB, _pGE->GetSceneView()->GetCameraData());

		// 乱数の種はフレームごとに進める(保存はしない)
		++m_cb.frameIndex;
		_pCtx->BindCB()->BindAndAttachDataComputeRootCBV(a_context.pCmdList, ROOT_OPTION_CB, m_cb);

		// テクスチャのバインドはグラフ側で済んでいる
		DispatchFullScreen(a_context);
	}



	void GTAOPass::Archive(Engine::Persistence::Archive& a_arch)
	{
		a_arch.Field("radius", m_cb.radius);
		a_arch.Field("radiusMaxPx", m_cb.radiusMaxPx);
		a_arch.Field("falloffRange", m_cb.falloffRange);
		a_arch.Field("thickness", m_cb.thickness);
		a_arch.Field("sliceCount", m_cb.sliceCount);
		a_arch.Field("stepCount", m_cb.stepCount);
		a_arch.Field("intensity", m_cb.intensity);
	}
}
