#pragma once
//==========================================================================================
//
// マテリアル(マテリアルアセット)
//
// 3層のまん中(型紙・描画用は MaterialTemplate.h を参照)。
//   ・型紙(MaterialTemplate)を ID で指し、値とテクスチャを型紙の並びで持つ
//   ・ファイルには名前で書く(型紙の並びが変わっても、名前が同じ値は引き継がれる)
//   ・描画用の値(MaterialRenderData)は、参照を引いたあと・編集したあとに一度だけ作る
//
// モデルの中のマテリアル(GLTF から取り込んだもの)も、ユーザーが作るマテリアルの
// ファイル(.ojmtrl)も同じこの型。指す側は「モデルの中の枠」か「マテリアルの GUID」で指す。
//
//==========================================================================================
#include "MaterialTemplate.h"

namespace Engine::Resource
{
	enum class EAlpha : uint8_t
	{
		Opaque = 0,			// アルファ値を無視してすべてを不透明としてレンダリング
		Mask = 1,			// アルファ値が閾値以下なら描画しない
		Blend = 2			// アルファ値に基づいて背景色と描画する色を混ぜる
	};

	// 値1つ(型紙の MaterialParamDesc と同じ並び)
	struct MaterialValue
	{
		std::string		name;			// 型紙での名前
		Math::Vector4	value = {};		// 値(使わない成分は 0)
	};

	// テクスチャ1枠(型紙の MaterialTextureDesc と同じ並び)
	struct MaterialTexture
	{
		std::string		name;			// 型紙での名前
		Core::GUID		guid = {};		// 保存する参照(空なら型紙の既定の色)
		Handle<Texture>	handle = {};	// 実行時に引いた実体
	};

	//======================================================================================
	// 描画用のマテリアル
	//
	// 型紙の並びに従って詰めた値。描画のたびに名前で引き直さないよう、マテリアルが持っておく。
	// テクスチャは SRV の番号ではなくハンドルで持つ(読み直しで番号が変わっても追いかけられる)
	//======================================================================================
	struct MaterialRenderData
	{
		Math::Color		baseColor = { 1.0f, 1.0f, 1.0f, 1.0f };
		Math::Vector3	emissive = { 1.0f, 1.0f, 1.0f };
		float			metallic = 0.0f;
		float			roughness = 1.0f;
		Handle<Texture>	textures[StandardPBR::TEXTURE_COUNT] = {};	// StandardPBR::ETexture の並び

		EAlpha			alphaMode = EAlpha::Opaque;		// どのキューで描くか
		uint32_t		permutationFlags = 0;			// マテリアルから出る PSO の印(Graphics::EShaderPermutationFlags)
	};

	class Material
	{
	public:

		// ファイルの形式の印 : 型紙を持つ形になってから書くようにした
		static constexpr uint32_t FORMAT_ID = 0x3252544D;	// "MTR2"

		/// <summary>
		/// StandardPBR の既定値で作る
		/// </summary>
		Material();
		~Material() = default;
		NON_COPYABLE_MOVABLE(Material);

		/// <summary>
		/// 解放(テクスチャはハンドルだけなので、返すものは無い)
		/// </summary>
		void Release();

		/// <summary>
		/// 保存・読み込み(読み書きは MaterialIO と、モデルの中は ModelIO)
		/// </summary>
		/// <param name="a_ar">アーカイブ</param>
		/// <returns>読み込みで形式の印が合わなかったら false(型紙を持つ前の古い形)</returns>
		bool Archive(Persistence::Archive& a_ar);

		/// <summary>
		/// テクスチャの GUID から実体を引き(実体ができるまで待つ)、描画用の値を作り直す
		/// </summary>
		/// <param name="a_ctx">ビルドコンテキスト : 読み込み先のマネージャーと、転送を積むバッチ</param>
		void ResolveReferences(const ResourceBuildContext& a_ctx);

		/// <summary>
		/// 描画用の値を作り直す(値・透明モード・テクスチャのハンドルを変えたら呼ぶ)
		/// </summary>
		void BuildRenderData();

		/// <summary>
		/// 型紙を差し替える : 名前が同じ値・テクスチャは引き継ぎ、無いものは既定値にする
		/// </summary>
		/// <param name="a_templateGUID">型紙の ID(知らない ID なら StandardPBR)</param>
		void SetTemplate(const Core::GUID& a_templateGUID);

		// ---- アクセサ ----
		const MaterialTemplate& GetTemplate() const;
		const std::vector<MaterialValue>& GetValues() const { return m_values; }
		std::vector<MaterialValue>& RefValues() { return m_values; }				// エディターでの編集用(変えたら BuildRenderData)
		const std::vector<MaterialTexture>& GetTextures() const { return m_textures; }
		std::vector<MaterialTexture>& RefTextures() { return m_textures; }			// エディターでの編集用(変えたら BuildRenderData)
		const MaterialRenderData& GetRenderData() const { return m_renderData; }

		/// <summary>
		/// 型紙の並びで値を書く(取り込みのとき用。範囲外は何もしない)
		/// </summary>
		/// <param name="a_index">値の添え字</param>
		/// <param name="a_value">値</param>
		void SetValue(uint32_t a_index, const Math::Vector4& a_value);

		/// <summary>
		/// 型紙の並びでテクスチャの GUID を書く(取り込みのとき用。範囲外は何もしない)
		/// </summary>
		/// <param name="a_index">テクスチャの添え字</param>
		/// <param name="a_guid">テクスチャの GUID</param>
		void SetTextureGUID(uint32_t a_index, const Core::GUID& a_guid);

		// ---- 保存する値 ----
		std::string		name;							// 名前(モデルの中では枠の名前にもなる)
		EAlpha			alphaMode = EAlpha::Opaque;		// 透明モード

	private:

		Core::GUID						m_templateGUID = {};	// 型紙
		std::vector<MaterialValue>		m_values = {};			// 値(型紙の並び)
		std::vector<MaterialTexture>	m_textures = {};		// テクスチャ(型紙の並び)
		MaterialRenderData				m_renderData = {};		// 描画用(保存しない)
	};
}
