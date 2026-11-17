#pragma once
#include "Engine/Graphics/PipelineState/PSOKey.h"
#include "Engine/Graphics/Frame/DrawList/MeshDrawData.h"
#include "Engine/Graphics/Raytracing/DynamicRaytracingData.h"
#include "Engine/Graphics/Frame/DrawSubmitter/Descs/GPUSkiningSbumitDesc.h"
#include "Engine/Graphics/Frame/DrawSubmitter/Descs/ModelSubmitDesc.h"
#include "Engine/Graphics/Frame/DrawSubmitter/Descs/SpriteSubmitDesc.h"
#include "Engine/Graphics/Frame/DrawSubmitter/Descs/FontSubmitDesc.h"
#include "Engine/Graphics/Frame/DrawSubmitter/Descs/BoundarySubmitDesc.h"
#include "Engine/Graphics/Frame/DrawList/TrailData.h"
#include "Engine/Graphics/Frame/DrawSubmitter/SubmitTiming.h"

#include <intrin.h>

namespace Engine::ECS
{
	class World;
}

namespace Engine::Resource
{
	class ResourceManager;
	class Model;
	class Mesh;
	class Material;
	class Texture;
	struct ModelDrawCommand;
	struct ResolvedMaterial;
	struct MaterialRenderCache;
	struct DrawCommandCache;
}

namespace Engine::Graphics
{
	class GraphicsEngine;
	class RenderDevice;
	class DrawLists;
	class PipelineStateManager;
	class MeshBufferAllocator;
	class CameraPipelineManager;
	struct UIClipRect;

	//==========================================================================================
	// 描画要求の受け口
	//
	// アプリ側の描画システムから、モデル・UI・スキニングの要求を受け取り、
	// 描画アイテム(DrawLists)の形にして積む。積むだけで、GPUへ流すのは GraphicsEngine::Execute。
	//
	// モデルは「受け取るパス(ZPre・GBuffer など)の数だけ」アイテムになる。
	// パスの一覧は CameraPipelineManager がフレームの頭で作ったものを引く
	//==========================================================================================
	class DrawSubmitter
	{
	public:

		//--------------------------------------------------------------------------------------------
		// 初期化
		//--------------------------------------------------------------------------------------------
		// 引く先(どれも GraphicsEngine の持ち物)を控える。
		// DrawLists / PSO管理 / メッシュバッファ / カメラ管理 / デバイスを作った後に呼ぶこと
		void Init(GraphicsEngine* a_pGraphicsEngine);

		//--------------------------------------------------------------------------------------------
		// 計測 : モデルの積み込みの区間ごとの時間(SubmitTiming.h)
		//--------------------------------------------------------------------------------------------

		/// <summary>
		/// 区間ごとの時間を数えるか。止めている間は数えない(積算値も残る)
		/// </summary>
		void SetTimingEnabled(bool a_isEnabled) { m_isTiming = a_isEnabled; }

		/// <summary>
		/// 積算値を 0 に戻す
		/// </summary>
		void ResetTiming() { m_timing = {}; }

		/// <summary>
		/// 積算値。単位は __rdtsc のカウント
		/// </summary>
		const SubmitTiming& GetTiming() const { return m_timing; }

		//--------------------------------------------------------------------------------------------
		// 計算コマンド : スキニング
		//--------------------------------------------------------------------------------------------

		/// <summary>
		/// ワールドに積まれたアニメーションモデルの初期化要求(BLAS・アニメ用頂点領域)を処理する。
		/// そのワールドの描画(PreDraw)より前に呼ぶこと : 描画側は用意された頂点領域の位置を読む
		/// </summary>
		/// <param name="a_world">要求を積んだワールド</param>
		void ProcessDynamicRaytracingInit(ECS::World& a_world);

		/// <summary>
		/// GPUスキニングさせる命令
		/// </summary>
		/// <param name="a_desc">スキニングの要求(必須項目は GPUSkiningSubmitDesc を参照)</param>
		void SubmitSkinning(const GPUSkiningSubmitDesc& a_desc);

		//--------------------------------------------------------------------------------------------
		// 描画コマンド : モデル
		//--------------------------------------------------------------------------------------------

		/// <summary>
		/// 指定したモデルを指定の座標に描画する命令 : 即時実行ではなく、コマンドとしてためたのちに一括で実行される
		/// </summary>
		/// <param name="a_desc">描画の要求(必須項目は ModelSubmitDesc を参照)</param>
		void SubmitModel(const ModelSubmitDesc& a_desc);

		/// <summary>
		/// アニメーションするモデルを描画する命令 : 即時実行ではなく、コマンドとしてためたのちに一括で実行される。
		/// 頂点はスキニングのパスが変形したものを読むので、同じフレームで SubmitSkinning も積むこと
		/// </summary>
		/// <param name="a_desc">描画の要求(必須項目は AnimationModelSubmitDesc を参照)</param>
		void SubmitModel(const AnimationModelSubmitDesc& a_desc);

		/// <summary>
		/// グラウンドエフェクト用のグラウンド指定
		/// </summary>
		/// <param name="a_desc">登録の要求(必須項目は GroundModelSubmitDesc を参照)</param>
		void SubmitGroundModel(const GroundModelSubmitDesc& a_desc);

		/// <summary>
		/// 境界面を1枚描く命令 : 即時実行ではなく、コマンドとしてためたのちに BoundaryPass が描く。
		/// 立方体の境界なら面の数だけ呼ぶこと(1回 = 板ポリ1枚)
		/// </summary>
		/// <param name="a_desc">描画の要求(必須項目は BoundarySubmitDesc を参照)</param>
		void SubmitBoundary(const BoundarySubmitDesc& a_desc);

		/// <summary>
		/// トレイルの帯を1本描く命令 : 即時実行ではなく、コマンドとしてためたのちに TransparentPass が描く。
		/// 頂点はカメラへ向けて組み終えたもの(点ごとに左右2頂点の三角形ストリップ)。
		/// 積むのは Effect::TrailNodePool で、エフェクトから直接は呼ばない
		/// </summary>
		/// <param name="a_vertices">帯の頂点</param>
		/// <param name="a_texHandle">帯に貼る絵。無効なら色だけ</param>
		/// <param name="a_isAdditive">加算で重ねるか</param>
		/// <param name="a_sortPos">遠い順に並べるときに測る位置</param>
		void SubmitTrail(
			std::span<const TrailVertex> a_vertices,
			const Handle<Resource::Texture>& a_texHandle,
			bool a_isAdditive,
			const Math::Vector3& a_sortPos);

		//--------------------------------------------------------------------------------------------
		// 描画コマンド : UI
		//--------------------------------------------------------------------------------------------

		/// <summary>
		/// UI描画命令。座標系はピクセル(左上原点/Y下向き)。回転・アスペクト補正・
		/// ピボットはエンジン側でピクセル空間で計算するため、斜め回転でも歪まない。
		///
		/// 湾曲(curveK / curveOffsetX)は、弧の中心から横へ dx(px) 離れた点が k*dx^2 だけ下がる。
		/// 1つのUIが枠・中身・文字と複数のクアッドに分かれても、
		/// curveOffsetX を正しく渡せば全部が同じ1本の弧に乗る。
		/// 開き角などの作り手が触る値からの変換は Decoration::Resolve が持つ
		/// </summary>
		/// <param name="a_desc">描画の要求(必須項目は SpriteSubmitDesc を参照)</param>
		void SubmitUI(const SpriteSubmitDesc& a_desc);

		//--------------------------------------------------------------------------------------------
		// 描画コマンド : 文字
		//--------------------------------------------------------------------------------------------

		/// <summary>
		/// 2D文字列描画命令。座標系はピクセル(左上原点/Y下向き)。
		/// 行に切ってグリフを並べ、1文字ずつフォントのアトラスを貼ったUIとして積む(SubmitUI と同じ経路)。
		/// ピボット・行揃え・字間・カーニングはここで解決し、回転と湾曲は文字列全体を1枚として掛ける。
		/// フォントが読み込み中ならそのフレームは描かない
		/// </summary>
		/// <param name="a_desc">描画の要求(必須項目は FontSubmitDesc を参照)</param>
		void SubmitString(const FontSubmitDesc& a_desc);

	private:

		/// <summary>
		/// 計測中なら、a_refTick からの経過を区間へ足し、a_refTick を今の値へ進める
		/// </summary>
		void LapTiming(ESubmitSection a_section, uint64_t& a_refTick)
		{
			if (!m_isTiming) return;
			const uint64_t _now = __rdtsc();
			m_timing.ticks[static_cast<size_t>(a_section)] += _now - a_refTick;
			a_refTick = _now;
		}

		/// <summary>
		/// 計測中なら今のカウンター、止めていれば 0
		/// </summary>
		uint64_t BeginTiming() const { return m_isTiming ? __rdtsc() : 0; }

		// テクスチャハンドルからSRVのインデックスを取得する(引けなければ -1)
		int GetSRVIndexFromTextureHandle(const Handle<Resource::Texture>& a_texHandle) const;

		/// <summary>
		/// モデルのマテリアルを描画用に引き終わった値(テクスチャの SRV 番号まで)を用意し、
		/// このフレームの描画リストへモデルごとに1回だけ積む
		/// </summary>
		/// <remarks>
		/// 引き終わった値はモデルが覚えておく(Model::RefMaterialRenderCache)。
		/// 作り直すのは、マテリアルの値が変わったときと、まだ届いていないテクスチャがある間だけ。
		/// 同じフレームに同じモデルを何体描いても、積むのは最初の1回だけ
		/// </remarks>
		/// <param name="a_model">描くモデル</param>
		/// <param name="a_outOffset">このモデルのマテリアルの表の先頭(描画リストの中の位置)</param>
		/// <returns>描画用の値(マテリアルと同じ並び)</returns>
		const Resource::MaterialRenderCache& PrepareModelMaterials(const Resource::Model& a_model, uint32_t& a_outOffset);

		/// <summary>
		/// モデルの描画コマンドのキャッシュ(メッシュレットの位置・ノードの行列・パスごとの PSO とソートキー)を用意する
		/// </summary>
		/// <remarks>
		/// 覚えた値はモデルが持つ(Model::RefDrawCommandCache)。作り直すのは、モデルの版・マテリアルの版・
		/// パスの一覧の版のどれかが変わったときと、まだ作れない PSO がある間(フレームごとに1回)だけ
		/// </remarks>
		/// <param name="a_model">描くモデル</param>
		/// <param name="a_modelHandle">そのハンドル(ソートキーへ混ぜる)</param>
		/// <param name="a_materials">同じフレームに PrepareModelMaterials で用意したマテリアル</param>
		/// <returns>描画コマンドのキャッシュ(描画コマンドと同じ並び)</returns>
		const Resource::DrawCommandCache& PrepareDrawCommandCache(
			const Resource::Model& a_model,
			const Handle<Resource::Model>& a_modelHandle,
			const Resource::MaterialRenderCache& a_materials);

		/// <summary>
		/// 描画コマンドからメッシュと描画用のマテリアルを引く。どちらかが引けなければ false(呼び出し側は飛ばす)
		/// </summary>
		bool FetchDrawResources(
			const Resource::Model& a_model,
			const Resource::MaterialRenderCache& a_materials,
			const Resource::ModelDrawCommand& a_cmd,
			const Resource::Mesh*& a_pOutMesh,
			const Resource::ResolvedMaterial*& a_pOutMaterial);

		/// <summary>
		/// 描画用のマテリアルの値を GPU の形へ詰める(個体ごとの色の倍率はインスタンスデータで掛ける)
		/// </summary>
		static MeshMaterial ToMeshMaterial(const Resource::ResolvedMaterial& a_material);

		// 1つの描画コマンドを、モデルを受け取る全パスへ登録する共通処理。
		// (メッシュシェーダー用データ構築・PSO要求・描画アイテム登録をまとめて行う)
		// a_materialOffset はモデルのマテリアルの表の先頭(PrepareModelMaterials)
		void RegisterDrawCommandToPasses(
			const Handle<Resource::Model>& a_modelHandle,
			const Resource::ModelDrawCommand& a_cmd,
			const Resource::Mesh* a_pMesh,
			const Resource::ResolvedMaterial& a_material,
			uint32_t a_materialOffset,
			const Math::Matrix& a_mat,
			const Math::Matrix& a_prevMat,
			bool a_isAnimation,
			uint32_t a_animatedVertexStart,
			const Math::Color& a_albedoScale,
			const Math::Vector3& a_emissiveScale,
			const Math::Vector3& a_emissiveAdd,
			PSOKey a_psoKey,
			uint32_t a_lodStart = 0,
			uint32_t a_lodCount = 0,
			float a_fade = 1.0f);

		// キュー指定 : 1つの描画コマンドを、モデルを受け取る全パスへ登録する共通処理。
		// (メッシュシェーダー用データ構築・PSO要求・描画アイテム登録をまとめて行う)
		void RegisterDrawCommandToPasses(
			const EGeometryQueue& a_eGeoQue,
			const Handle<Resource::Model>& a_modelHandle,
			const Resource::ModelDrawCommand& a_cmd,
			const Resource::Mesh* a_pMesh,
			const Resource::ResolvedMaterial& a_material,
			uint32_t a_materialOffset,
			const Math::Matrix& a_mat,
			const Math::Matrix& a_prevMat,
			bool a_isAnimation,
			uint32_t a_animatedVertexStart,
			const Math::Color& a_albedoScale,
			const Math::Vector3& a_emissiveScale,
			const Math::Vector3& a_emissiveAdd,
			PSOKey a_psoKey,
			uint32_t a_lodStart = 0,
			uint32_t a_lodCount = 0,
			float a_fade = 1.0f);

		// LOD0 の a_cmdIndex 番目の描画コマンドに対応する LOD の段を、LOD の表へ積む。
		// 段が無い・表に収まらなければ a_outCount は 0(LOD0 だけで描く)
		void PushMeshLodData(
			const Resource::Model& a_model,
			size_t a_cmdIndex,
			const Resource::ModelDrawCommand& a_baseCmd,
			const Resource::Mesh* a_pBaseMesh,
			const Math::Vector4& a_worldSphere,
			uint32_t& a_outStart,
			uint32_t& a_outCount);

		// ピクセル空間で回転・アスペクト補正・ピボットを解決し、UIData(NDC基底)を
		// 1件バッファへ積む。
		// a_noiseTexIndex は効果のノイズのSRV番号(無ければ UI_NOISE_TEX_NONE)
		void PushUIData(uint32_t a_texIndex, uint32_t a_noiseTexIndex, const SpriteSubmitDesc& a_desc);

	private:

		// 引く先(借り物)。どれも GraphicsEngine の持ち物
		DrawLists* m_pDrawLists = nullptr;
		Resource::ResourceManager* m_pResourceManager = nullptr;
		PipelineStateManager* m_pPipelineStateManager = nullptr;
		MeshBufferAllocator* m_pMeshBufferAllocator = nullptr;
		CameraPipelineManager* m_pCameraPipelines = nullptr;
		RenderDevice* m_pRenderDevice = nullptr;

		// 描画解像度(UIのピクセル座標をNDCへ直すのに使う)
		UINT m_renderWidth = 0;
		UINT m_renderHeight = 0;

		// 計測(SetTimingEnabled で有効にしたときだけ数える)
		bool m_isTiming = false;
		SubmitTiming m_timing = {};
	};
}
