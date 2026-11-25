#include "Engine/Graphics/RenderingPipeline/StandardPipeline/StandardPipeline.h"

#include "Engine/Graphics/RenderingPipeline/PassMetaRegistry/PassMetaRegistry.h"
#include "Engine/Graphics/RenderingPipeline/RenderGraph/RenderGraph.h"

#include "Engine/Graphics/RenderingPipeline/RenderingPasses/Geometry/ZPrePass/ZPrePass.h"
#include "Engine/Graphics/RenderingPipeline/RenderingPasses/Geometry/GBufferPass/GBufferPass.h"
#include "Engine/Graphics/RenderingPipeline/RenderingPasses/Lighting/Shadow/RaytracingShadowPass/RaytracingShadowPass.h"
#include "Engine/Graphics/RenderingPipeline/RenderingPasses/Lighting/RaytracingGIPass/RaytracingGIPass.h"
#include "Engine/Graphics/RenderingPipeline/RenderingPasses/Lighting/RaytracingReflectionPass/RaytracingReflectionPass.h"
#include "Engine/Graphics/RenderingPipeline/RenderingPasses/Lighting/Shadow/ShadowMapPass/ShadowMapPass.h"
#include "Engine/Graphics/RenderingPipeline/RenderingPasses/Lighting/Shadow/ShadowMapMaskPass/ShadowMapMaskPass.h"
#include "Engine/Graphics/RenderingPipeline/RenderingPasses/Utility/CopyPass/CopyPass.h"
#include "Engine/Graphics/RenderingPipeline/RenderingPasses/PostEffect/Denoise/Shadow/ShadowTemporalAccumulationPass/ShadowTemporalAccumulationPass.h"
#include "Engine/Graphics/RenderingPipeline/RenderingPasses/PostEffect/Denoise/Shadow/ShadowSpatialDenoisePass/ShadowSpatialDenoisePass.h"
#include "Engine/Graphics/RenderingPipeline/RenderingPasses/PostEffect/Denoise/GI/GITemporalAccumulationPass/GITemporalAccumulationPass.h"
#include "Engine/Graphics/RenderingPipeline/RenderingPasses/PostEffect/Denoise/GI/GISpatialDenoisePass/GISpatialDenoisePass.h"
#include "Engine/Graphics/RenderingPipeline/RenderingPasses/UpScale/UpScalePass/UpScalePass.h"
#include "Engine/Graphics/RenderingPipeline/RenderingPasses/Lighting/DeferredLightingPass/DeferredLightingPass.h"
#include "Engine/Graphics/RenderingPipeline/RenderingPasses/Sky/SkyPass/SkyPass.h"
#include "Engine/Graphics/RenderingPipeline/RenderingPasses/Geometry/ParticlePass/ParticlePass.h"
#include "Engine/Graphics/RenderingPipeline/RenderingPasses/PostEffect/AntiAliasing/TAAPass/TAAPass.h"
#include "Engine/Graphics/RenderingPipeline/RenderingPasses/PostEffect/DoF/CoCPass/CoCPass.h"
#include "Engine/Graphics/RenderingPipeline/RenderingPasses/PostEffect/DoF/DoFPass/DoFPass.h"
#include "Engine/Graphics/RenderingPipeline/RenderingPasses/PostEffect/Bloom/BloomExtractPass/BloomExtractPass.h"
#include "Engine/Graphics/RenderingPipeline/RenderingPasses/PostEffect/Blur/GaussianBlurPass/GaussianBlurPass.h"
#include "Engine/Graphics/RenderingPipeline/RenderingPasses/PostEffect/Bloom/KawaseBlurPass/KawaseBlurPass.h"
#include "Engine/Graphics/RenderingPipeline/RenderingPasses/PostEffect/Bloom/BloomCompositePass/BloomCompositePass.h"
#include "Engine/Graphics/RenderingPipeline/RenderingPasses/PostEffect/Bloom/ScreenSpaceLensFlarePass/ScreenSpaceLensFlarePass.h"
#include "Engine/Graphics/RenderingPipeline/RenderingPasses/PostEffect/Blur/RadialBlurPass/RadialBlurPass.h"
#include "Engine/Graphics/RenderingPipeline/RenderingPasses/PostEffect/Distortion/FishEyePass/FishEyePass.h"
#include "Engine/Graphics/RenderingPipeline/RenderingPasses/Geometry/DebugLinePass/DebugLinePass.h"
#include "Engine/Graphics/RenderingPipeline/RenderingPasses/UI/UIPass/UIPass.h"
#include "Engine/Graphics/RenderingPipeline/RenderingPasses/PostEffect/ToneMap/ToneMapPass/ToneMapPass.h"
#include "Engine/Graphics/RenderingPipeline/RenderingPasses/Present/FinalOutputPass/FinalOutputPass.h"

namespace Engine::Graphics::Pipeline
{
	namespace
	{
		// ノードの置き場所 : 左から右へ流れるように、列と行で並べる
		constexpr float COLUMN_WIDTH = 360.0f;
		constexpr float ROW_HEIGHT = 250.0f;

		Math::Vector2 NodePos(int a_column, int a_row)
		{
			return Math::Vector2(40.0f + COLUMN_WIDTH * a_column, 40.0f + ROW_HEIGHT * a_row);
		}

		// パスを1つ足して、表示名と置き場所まで決める
		template<typename T>
		T* AddPass(RenderGraph& a_graph, const PassMetaRegistry& a_registry,
			const std::string& a_name, int a_column, int a_row)
		{
			Pass* _pPass = a_graph.AddPass(a_registry, a_registry.GetTypeID<T>());
			if (!_pPass)
			{
				ENGINE_WARNING("[StandardPipeline] パスを作れませんでした : %s", a_name.c_str());
				return nullptr;
			}

			// 同じ型を複数置くので、どれがどれか分かるように名前を付け替える。
			// 名前はPSOのキーにも使われるので、段ごとに変えておく
			if (!a_name.empty()) _pPass->SetName(a_name);
			_pPass->SetEditorPos(NodePos(a_column, a_row));

			return static_cast<T*>(_pPass);
		}

		// つなぎを1本張る : 失敗したら分かるように出しておく
		bool Link(RenderGraph& a_graph,
			Pass* a_pSrc, const char* a_srcPin,
			Pass* a_pDst, const char* a_dstPin)
		{
			if (!a_pSrc || !a_pDst) return false;

			const bool _isOK = a_graph.Link(
				a_pSrc->GetGUID(), Pass::MakeSlotID(a_srcPin),
				a_pDst->GetGUID(), Pass::MakeSlotID(a_dstPin));

			if (!_isOK)
			{
				ENGINE_WARNING("[StandardPipeline] 繋げませんでした : %s.%s -> %s.%s",
					a_pSrc->GetName().c_str(), a_srcPin,
					a_pDst->GetName().c_str(), a_dstPin);
			}
			return _isOK;
		}

		// 標準の構成で置くパス。置く関数が書き、つなぐ関数が読む
		struct StandardPasses
		{
			ZPrePass* pZPre = nullptr;
			GBufferPass* pGBuffer = nullptr;
			CopyPass* pPrevDepth = nullptr;
			CopyPass* pPrevNormal = nullptr;
			CopyPass* pVelocityCopy = nullptr;
			RaytracingShadowPass* pRayShadow = nullptr;
			RaytracingGIPass* pRayGI = nullptr;
			RaytracingReflectionPass* pRayReflection = nullptr;
			ShadowTemporalAccumulationPass* pShadowTA = nullptr;
			ShadowSpatialDenoisePass* pShadowSpatial = nullptr;
			ShadowMapPass* pShadowMap = nullptr;
			ShadowMapMaskPass* pShadowMapMask = nullptr;
			GISpatialDenoisePass* pGIPreSpatial = nullptr;
			GITemporalAccumulationPass* pGITA = nullptr;
			GISpatialDenoisePass* pGISpatial = nullptr;
			UpScalePass* pUpScale = nullptr;
			DeferredLightingPass* pLighting = nullptr;
			SkyPass* pSky = nullptr;
			ParticlePass* pParticle = nullptr;
			TAAPass* pTAA = nullptr;
			CoCPass* pCoC = nullptr;
			DoFPass* pDoF = nullptr;
			BloomExtractPass* pBloomExtract = nullptr;
			GaussianBlurPass* pBloomDown[4] = {};
			KawaseBlurPass* pKawase = nullptr;
			BloomCompositePass* pBloomComposite = nullptr;
			ScreenSpaceLensFlarePass* pLensFlare = nullptr;
			RadialBlurPass* pRadial = nullptr;
			FishEyePass* pFishEye = nullptr;
			DebugLinePass* pDebugLine = nullptr;
			UIPass* pUI = nullptr;
			ToneMapPass* pToneMap = nullptr;
			Pass* pFinal = nullptr;	// グラフの出口
		};

		// 今入っているものを全部捨てる
		void RemoveAllPasses(RenderGraph& a_graph)
		{
			std::vector<Core::GUID> _guidVec = {};
			_guidVec.reserve(a_graph.GetPasses().size());
			for (const auto& _upPass : a_graph.GetPasses())
			{
				if (_upPass) _guidVec.push_back(_upPass->GetGUID());
			}
			for (const Core::GUID& _guid : _guidVec)
			{
				a_graph.RemovePass(_guid);
			}
		}

		// ジオメトリ・前フレームの GBuffer・速度の写し
		void AddGeometryPasses(RenderGraph& a_graph, const PassMetaRegistry& a_registry, StandardPasses& a_passes)
		{
			//----------------------------------------------------------------------------------
			// ジオメトリ
			//----------------------------------------------------------------------------------
			// 深度だけを先に埋める。GBuffer はこの深度を受け取るのでクリアしない
			a_passes.pZPre = AddPass<ZPrePass>(a_graph, a_registry, "ZPrePass", 0, 0);
			a_passes.pGBuffer = AddPass<GBufferPass>(a_graph, a_registry, "GBufferPass", 1, 0);

			//----------------------------------------------------------------------------------
			// 前フレームのGBuffer
			//
			// デノイズの再投影に要る。2枚組(History)にしてあるので、
			// 「前フレームを読む」と宣言したピンからは1つ前の中身が返る。
			// 実行順はどこでもよく、書き手と読み手が待ち合わせない
			//----------------------------------------------------------------------------------
			a_passes.pPrevDepth = AddPass<CopyPass>(a_graph, a_registry, "PrevDepthPass", 2, 3);
			if (a_passes.pPrevDepth) a_passes.pPrevDepth->Configure("PrevDepth", 3, true);

			a_passes.pPrevNormal = AddPass<CopyPass>(a_graph, a_registry, "PrevNormalPass", 2, 4);
			if (a_passes.pPrevNormal) a_passes.pPrevNormal->Configure("PrevNormal", 2, true);

			//----------------------------------------------------------------------------------
			// 速度バッファの写し
			//
			// 空は自分が描いたピクセルの速度も書き足すが、それはTAAのためのもので、
			// デノイズが読むのは「モデルが描いた速度」だけでよい。
			// 同じリソースへ空が描き足すと、デノイズが空(=ライティングの後)を待つことになり、
			// ライティングがデノイズを待つ関係と噛み合わなくなる(循環)。
			// 写しを1枚挟んで、空が描き足す先をモデルのものと分けている
			//----------------------------------------------------------------------------------
			a_passes.pVelocityCopy = AddPass<CopyPass>(a_graph, a_registry, "SceneVelocityPass", 2, 5);
			if (a_passes.pVelocityCopy) a_passes.pVelocityCopy->Configure("SceneVelocity", 2);
		}

		// レイトレ・影と GI のデノイズ・シャドウマップ・ライティング・空・パーティクル
		void AddLightingPasses(RenderGraph& a_graph, const PassMetaRegistry& a_registry, StandardPasses& a_passes)
		{
			//----------------------------------------------------------------------------------
			// レイトレーシング
			//----------------------------------------------------------------------------------
			a_passes.pRayShadow = AddPass<RaytracingShadowPass>(a_graph, a_registry, "RaytracingShadowPass", 2, 0);
			a_passes.pRayGI = AddPass<RaytracingGIPass>(a_graph, a_registry, "RaytracingGIPass", 2, 1);
			a_passes.pRayReflection = AddPass<RaytracingReflectionPass>(a_graph, a_registry, "RaytracingReflectionPass", 2, 2);

			//----------------------------------------------------------------------------------
			// デノイズ(影)
			//
			// 時間方向にためてから、空間方向にならす
			//----------------------------------------------------------------------------------
			a_passes.pShadowTA = AddPass<ShadowTemporalAccumulationPass>(a_graph, a_registry, "ShadowTemporalAccumulationPass", 3, 0);
			a_passes.pShadowSpatial = AddPass<ShadowSpatialDenoisePass>(a_graph, a_registry, "ShadowSpatialDenoisePass", 4, 0);
			if (a_passes.pShadowSpatial) a_passes.pShadowSpatial->SetResourceName("DenoisedShadow");

			//----------------------------------------------------------------------------------
			// シャドウマップ
			//
			// 主光源の影をレイトレの代わりに求める。どちらで求めるかはシーンの設定で決まり、
			// 使わない側は何もしないので、両方を置いたままにしておく。
			// マスクはデノイズ後の影へ描き足す(シャドウマップの影は時間方向にためなくてよい)
			//----------------------------------------------------------------------------------
			a_passes.pShadowMap = AddPass<ShadowMapPass>(a_graph, a_registry, "ShadowMapPass", 4, 2);
			a_passes.pShadowMapMask = AddPass<ShadowMapMaskPass>(a_graph, a_registry, "ShadowMapMaskPass", 5, 0);

			//----------------------------------------------------------------------------------
			// デノイズ(GI)
			//
			// 生のGIはノイズが強いので、時間方向にためる前に一度ならしておく。
			// 反復はノードを並べて表す方針なので、段ごとに1ノード置く
			//----------------------------------------------------------------------------------
			a_passes.pGIPreSpatial = AddPass<GISpatialDenoisePass>(a_graph, a_registry, "GIPreSpatialDenoisePass", 3, 1);
			if (a_passes.pGIPreSpatial) a_passes.pGIPreSpatial->Configure("RayGIDenoised", 2);

			a_passes.pGITA = AddPass<GITemporalAccumulationPass>(a_graph, a_registry, "GITemporalAccumulationPass", 4, 1);

			a_passes.pGISpatial = AddPass<GISpatialDenoisePass>(a_graph, a_registry, "GISpatialDenoisePass", 5, 1);
			if (a_passes.pGISpatial) a_passes.pGISpatial->Configure("FinalGI", 2);

			// GIはハーフ解像度で回っているので、ここでフル解像度へ戻す
			a_passes.pUpScale = AddPass<UpScalePass>(a_graph, a_registry, "UpScalePass", 6, 1);

			//----------------------------------------------------------------------------------
			// ライティング
			//----------------------------------------------------------------------------------
			a_passes.pLighting = AddPass<DeferredLightingPass>(a_graph, a_registry, "DeferredLightingPass", 7, 0);
			a_passes.pSky = AddPass<SkyPass>(a_graph, a_registry, "SkyPass", 8, 0);
			a_passes.pParticle = AddPass<ParticlePass>(a_graph, a_registry, "ParticlePass", 9, 0);
		}

		// TAA・被写界深度・ブルーム・レンズフレア・歪み
		void AddPostProcessPasses(RenderGraph& a_graph, const PassMetaRegistry& a_registry, StandardPasses& a_passes)
		{
			//----------------------------------------------------------------------------------
			// ポストプロセス
			//----------------------------------------------------------------------------------
			a_passes.pTAA = AddPass<TAAPass>(a_graph, a_registry, "TAAPass", 10, 0);

			// 被写界深度 : ボカした絵にTAAを掛けると履歴がにじむので、必ずTAAの後
			a_passes.pCoC = AddPass<CoCPass>(a_graph, a_registry, "CoCPass", 10, 1);
			a_passes.pDoF = AddPass<DoFPass>(a_graph, a_registry, "DoFPass", 11, 0);

			//----------------------------------------------------------------------------------
			// 川瀬式ブルーム
			//
			//   抽出(等倍) → 1/2 → 1/4 → 1/8 → 1/16 と縮小しながらガウシアンブラー
			//              → 4枚を平均して1枚に → メインカラーへ加算
			//
			// 縮小率ごとにボケの広がりが変わるので、それを重ねると
			// 「芯は明るく、外へ行くほどゆるく広がる」ブルーム特有の減衰になる。
			// 等倍へ戻す拡大パスは持たない。合流がUVでサンプリングするので、
			// 解像度の違いはサンプラーのバイリニアが吸収する
			//----------------------------------------------------------------------------------
			a_passes.pBloomExtract = AddPass<BloomExtractPass>(a_graph, a_registry, "BloomExtractPass", 12, 0);

			// 各段の解像度スケール
			constexpr float BLOOM_SCALES[4] = { 0.5f, 0.25f, 0.125f, 0.0625f };

			// ブラーの広がり。すべて縮小後の低解像度で回るので広め(5x5)に取れる
			constexpr float BLUR_SIGMA = 1.2f;
			constexpr int   BLUR_TAP_RADIUS = 2;

			for (int _i = 0; _i < 4; ++_i)
			{
				const std::string _name = "BloomBlurDownPass" + std::to_string(_i);
				a_passes.pBloomDown[_i] = AddPass<GaussianBlurPass>(a_graph, a_registry, _name, 13, _i);
				if (!a_passes.pBloomDown[_i]) continue;

				a_passes.pBloomDown[_i]->Configure(
					"BloomBlurDown" + std::to_string(_i), BLOOM_SCALES[_i], BLUR_SIGMA, BLUR_TAP_RADIUS);
			}

			a_passes.pKawase = AddPass<KawaseBlurPass>(a_graph, a_registry, "KawaseBlurPass", 14, 0);
			a_passes.pBloomComposite = AddPass<BloomCompositePass>(a_graph, a_registry, "BloomCompositePass", 15, 0);

			// レンズフレア : まとめたブルームを中心で折り返して足す。ブルームを足し終えた絵に重ねる
			a_passes.pLensFlare = AddPass<ScreenSpaceLensFlarePass>(a_graph, a_registry, "ScreenSpaceLensFlarePass", 15, 1);

			// ラジアルブラーはブルームの後。
			// 光ったところごと放射状に流れてほしいので、逆にすると跡だけが後から光る
			a_passes.pRadial = AddPass<RadialBlurPass>(a_graph, a_registry, "RadialBlurPass", 16, 0);

			// 魚眼はラジアルブラーの後。
			// 引きずった跡ごとレンズで歪んでほしい
			a_passes.pFishEye = AddPass<FishEyePass>(a_graph, a_registry, "FishEyePass", 17, 0);
		}

		// UI・トーンマップ・出口
		void AddOutputPasses(RenderingPipelineAsset& a_asset, RenderGraph& a_graph, const PassMetaRegistry& a_registry, StandardPasses& a_passes)
		{
			//----------------------------------------------------------------------------------
			// UI(ポストプロセスの後に重ねる)
			//----------------------------------------------------------------------------------
			a_passes.pDebugLine = AddPass<DebugLinePass>(a_graph, a_registry, "DebugLinePass", 18, 0);
			a_passes.pUI = AddPass<UIPass>(a_graph, a_registry, "UIPass", 19, 0);

			//----------------------------------------------------------------------------------
			// 提示
			//----------------------------------------------------------------------------------
			a_passes.pToneMap = AddPass<ToneMapPass>(a_graph, a_registry, "ToneMapPass", 20, 0);

			// グラフの出口。捨てたぶんを足し直す
			a_asset.EnsureFinalPass();

			for (const auto& _upPass : a_graph.GetPasses())
			{
				if (!_upPass) continue;
				if (!a_registry.IsFinalPassType(_upPass->GetTypeID())) continue;

				a_passes.pFinal = _upPass.get();
				a_passes.pFinal->SetEditorPos(NodePos(21, 0));
				break;
			}
		}

		void LinkGeometryAndLighting(RenderGraph& a_graph, const StandardPasses& a_passes)
		{
			// ---- ジオメトリ ----
			Link(a_graph, a_passes.pZPre, "Depth", a_passes.pGBuffer, "PreDepth");

			// ---- 前フレームのGBuffer / 速度の写し ----
			Link(a_graph, a_passes.pGBuffer, "Depth", a_passes.pPrevDepth, "Source");
			Link(a_graph, a_passes.pGBuffer, "Normal", a_passes.pPrevNormal, "Source");
			Link(a_graph, a_passes.pGBuffer, "Velocity", a_passes.pVelocityCopy, "Source");

			// ---- レイトレ ----
			Link(a_graph, a_passes.pGBuffer, "Normal", a_passes.pRayShadow, "Normal");
			Link(a_graph, a_passes.pGBuffer, "Depth", a_passes.pRayShadow, "Depth");
			Link(a_graph, a_passes.pGBuffer, "Normal", a_passes.pRayGI, "Normal");
			Link(a_graph, a_passes.pGBuffer, "Depth", a_passes.pRayGI, "Depth");
			Link(a_graph, a_passes.pGBuffer, "Depth", a_passes.pRayReflection, "Depth");
			Link(a_graph, a_passes.pGBuffer, "Normal", a_passes.pRayReflection, "Normal");

			// ---- 影のデノイズ ----
			Link(a_graph, a_passes.pRayShadow, "Shadow", a_passes.pShadowTA, "Shadow");
			Link(a_graph, a_passes.pGBuffer, "Velocity", a_passes.pShadowTA, "Velocity");
			Link(a_graph, a_passes.pShadowTA, "HistoryOut", a_passes.pShadowTA, "History");	// 前フレームの自分
			Link(a_graph, a_passes.pGBuffer, "Depth", a_passes.pShadowTA, "Depth");
			Link(a_graph, a_passes.pGBuffer, "Normal", a_passes.pShadowTA, "Normal");
			Link(a_graph, a_passes.pPrevDepth, "Result", a_passes.pShadowTA, "PrevDepth");
			Link(a_graph, a_passes.pPrevNormal, "Result", a_passes.pShadowTA, "PrevNormal");

			Link(a_graph, a_passes.pShadowTA, "HistoryOut", a_passes.pShadowSpatial, "Shadow");
			Link(a_graph, a_passes.pGBuffer, "Depth", a_passes.pShadowSpatial, "Depth");
			Link(a_graph, a_passes.pGBuffer, "Normal", a_passes.pShadowSpatial, "Normal");

			// ---- シャドウマップ : デノイズ後の影へ描き足す ----
			Link(a_graph, a_passes.pShadowSpatial, "Result", a_passes.pShadowMapMask, "Shadow");
			Link(a_graph, a_passes.pGBuffer, "Depth", a_passes.pShadowMapMask, "Depth");
			Link(a_graph, a_passes.pGBuffer, "Normal", a_passes.pShadowMapMask, "Normal");
			Link(a_graph, a_passes.pShadowMap, "ShadowMap", a_passes.pShadowMapMask, "ShadowMap");

			// ---- GIのデノイズ ----
			Link(a_graph, a_passes.pRayGI, "GI", a_passes.pGIPreSpatial, "GI");
			Link(a_graph, a_passes.pGBuffer, "Depth", a_passes.pGIPreSpatial, "Depth");
			Link(a_graph, a_passes.pGBuffer, "Normal", a_passes.pGIPreSpatial, "Normal");

			Link(a_graph, a_passes.pGIPreSpatial, "Result", a_passes.pGITA, "GI");
			Link(a_graph, a_passes.pGBuffer, "Velocity", a_passes.pGITA, "Velocity");
			Link(a_graph, a_passes.pGITA, "HistoryOut", a_passes.pGITA, "History");			// 前フレームの自分
			Link(a_graph, a_passes.pGBuffer, "Depth", a_passes.pGITA, "Depth");
			Link(a_graph, a_passes.pGBuffer, "Normal", a_passes.pGITA, "Normal");
			Link(a_graph, a_passes.pPrevDepth, "Result", a_passes.pGITA, "PrevDepth");
			Link(a_graph, a_passes.pPrevNormal, "Result", a_passes.pGITA, "PrevNormal");

			Link(a_graph, a_passes.pGITA, "HistoryOut", a_passes.pGISpatial, "GI");
			Link(a_graph, a_passes.pGBuffer, "Depth", a_passes.pGISpatial, "Depth");
			Link(a_graph, a_passes.pGBuffer, "Normal", a_passes.pGISpatial, "Normal");

			Link(a_graph, a_passes.pGISpatial, "Result", a_passes.pUpScale, "GI");
			Link(a_graph, a_passes.pGBuffer, "Depth", a_passes.pUpScale, "Depth");
			Link(a_graph, a_passes.pGBuffer, "Normal", a_passes.pUpScale, "Normal");

			// ---- ライティング ----
			Link(a_graph, a_passes.pGBuffer, "Albedo", a_passes.pLighting, "Albedo");
			Link(a_graph, a_passes.pGBuffer, "Normal", a_passes.pLighting, "Normal");
			Link(a_graph, a_passes.pGBuffer, "Material", a_passes.pLighting, "Material");
			Link(a_graph, a_passes.pGBuffer, "Emissive", a_passes.pLighting, "Emissive");
			Link(a_graph, a_passes.pGBuffer, "Depth", a_passes.pLighting, "Depth");
			Link(a_graph, a_passes.pShadowMapMask, "Shadow", a_passes.pLighting, "Shadow");
			Link(a_graph, a_passes.pUpScale, "Result", a_passes.pLighting, "GI");
			Link(a_graph, a_passes.pRayReflection, "Reflection", a_passes.pLighting, "Reflection");

			// ---- 空 : ライティングの結果と速度へ描き足す ----
			Link(a_graph, a_passes.pGBuffer, "Depth", a_passes.pSky, "Depth");
			Link(a_graph, a_passes.pLighting, "Color", a_passes.pSky, "Color");
			Link(a_graph, a_passes.pVelocityCopy, "Result", a_passes.pSky, "Velocity");

			// ---- パーティクル : 空の後の絵へ重ねる ----
			Link(a_graph, a_passes.pGBuffer, "Depth", a_passes.pParticle, "Depth");
			Link(a_graph, a_passes.pSky, "Color", a_passes.pParticle, "Color");
		}

		void LinkPostProcessAndOutput(RenderGraph& a_graph, const StandardPasses& a_passes)
		{
			// ---- TAA ----
			Link(a_graph, a_passes.pParticle, "Color", a_passes.pTAA, "Color");
			Link(a_graph, a_passes.pTAA, "HistoryOut", a_passes.pTAA, "History");			// 前フレームの自分
			Link(a_graph, a_passes.pSky, "Velocity", a_passes.pTAA, "Velocity");
			Link(a_graph, a_passes.pGBuffer, "Depth", a_passes.pTAA, "Depth");
			Link(a_graph, a_passes.pGBuffer, "Normal", a_passes.pTAA, "Normal");

			// ---- 被写界深度 ----
			Link(a_graph, a_passes.pGBuffer, "Depth", a_passes.pCoC, "Depth");
			Link(a_graph, a_passes.pTAA, "HistoryOut", a_passes.pDoF, "Color");
			Link(a_graph, a_passes.pCoC, "CoC", a_passes.pDoF, "CoC");

			// ---- ブルーム ----
			Link(a_graph, a_passes.pDoF, "Result", a_passes.pBloomExtract, "Color");

			for (int _i = 0; _i < 4; ++_i)
			{
				// 1つ前の段を入力にして半分ずつ小さくしていく
				Pass* _pSrc = (_i == 0) ? static_cast<Pass*>(a_passes.pBloomExtract) : static_cast<Pass*>(a_passes.pBloomDown[_i - 1]);
				Link(a_graph, _pSrc, "Result", a_passes.pBloomDown[_i], "Color");
			}

			Link(a_graph, a_passes.pBloomDown[0], "Result", a_passes.pKawase, "Down0");
			Link(a_graph, a_passes.pBloomDown[1], "Result", a_passes.pKawase, "Down1");
			Link(a_graph, a_passes.pBloomDown[2], "Result", a_passes.pKawase, "Down2");
			Link(a_graph, a_passes.pBloomDown[3], "Result", a_passes.pKawase, "Down3");

			Link(a_graph, a_passes.pDoF, "Result", a_passes.pBloomComposite, "Color");
			Link(a_graph, a_passes.pKawase, "Result", a_passes.pBloomComposite, "Bloom");

			// ---- レンズフレア ----
			Link(a_graph, a_passes.pBloomComposite, "Result", a_passes.pLensFlare, "Color");
			Link(a_graph, a_passes.pKawase, "Result", a_passes.pLensFlare, "Bloom");

			// ---- 歪み ----
			Link(a_graph, a_passes.pLensFlare, "Result", a_passes.pRadial, "Color");
			Link(a_graph, a_passes.pRadial, "Result", a_passes.pFishEye, "Color");

			// ---- UI ----
			Link(a_graph, a_passes.pGBuffer, "Depth", a_passes.pDebugLine, "Depth");
			Link(a_graph, a_passes.pFishEye, "Result", a_passes.pDebugLine, "Color");
			Link(a_graph, a_passes.pDebugLine, "Color", a_passes.pUI, "Color");

			// ---- 提示 ----
			Link(a_graph, a_passes.pUI, "Color", a_passes.pToneMap, "Color");
			Link(a_graph, a_passes.pToneMap, "Result", a_passes.pFinal, FinalOutputPass::INPUT_NAME);
		}
	}

	bool BuildStandardPipeline(RenderingPipelineAsset& a_asset, const PassMetaRegistry& a_registry)
	{
		RenderGraph* _pGraph = a_asset.RefRenderGraph();
		if (!_pGraph) return false;

		RenderGraph& _graph = *_pGraph;
		RemoveAllPasses(_graph);

		// パスを置く(置く順はそのままグラフの並びになる)
		StandardPasses _passes = {};
		AddGeometryPasses(_graph, a_registry, _passes);
		AddLightingPasses(_graph, a_registry, _passes);
		AddPostProcessPasses(_graph, a_registry, _passes);
		AddOutputPasses(a_asset, _graph, a_registry, _passes);

		// つなぐ
		LinkGeometryAndLighting(_graph, _passes);
		LinkPostProcessAndOutput(_graph, _passes);

		//----------------------------------------------------------------------------------
		// 並べ替えまで通しておく
		//----------------------------------------------------------------------------------
		a_asset.SetDirty();
		a_asset.Compile();

		return true;
	}
}
