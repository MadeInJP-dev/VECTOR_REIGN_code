#pragma once
//==========================================================================================
//
// マテリアルの型紙(MaterialTemplate)
//
// マテリアルを3層に分けたうちのいちばん下。
//   型紙             : 使うシェーダーと、値・テクスチャの並び(名前・型・既定値)
//   マテリアルアセット : 型紙を指し、名前で引く値とテクスチャを持つ(Material)
//   描画用           : 型紙の並びに従って詰めた、GPU へ渡す値(MaterialRenderData)
//
// 今は組み込みの StandardPBR だけ。中身は描画側の MeshMaterial と同じ並びなので、
// シェーダーは共通のものを使う。型紙を増やすときは、ここへ足して
// 描画用の詰め方(Material::BuildRenderData)とパスのシェーダーを型紙ごとに選ぶ。
//
//==========================================================================================
namespace Engine::Resource
{
	// 値の型(エディターの出し方と、ファイルに書く成分の数が変わる)
	enum class EMaterialParamType : uint8_t
	{
		Float,		// 1成分
		Vector3,	// 3成分
		Color,		// 4成分(色として編集する)
	};

	/// <summary>値1つぶんの説明</summary>
	struct MaterialParamDesc
	{
		std::string_view	name;					// ファイルとエディターでの名前
		EMaterialParamType	type;					// 型
		Math::Vector4		defaultValue;			// 既定値(使わない成分は 0)
		float				minValue = 0.0f;		// エディターで動かせる下限
		float				maxValue = FLT_MAX;		// エディターで動かせる上限
	};

	/// <summary>テクスチャ1枠ぶんの説明</summary>
	struct MaterialTextureDesc
	{
		std::string_view	name;					// ファイルとエディターでの名前
		Math::Color			defaultColor;			// 指定が無いときに使う単色テクスチャの色(TexColor)
	};

	/// <summary>型紙</summary>
	struct MaterialTemplate
	{
		Core::GUID							guid;		// マテリアルアセットが指す ID
		std::string_view					name;		// 表示名
		std::span<const MaterialParamDesc>	params;		// 値の並び
		std::span<const MaterialTextureDesc> textures;	// テクスチャの並び
	};

	//======================================================================================
	// 組み込みの型紙 : StandardPBR(GLTF の metallic-roughness と同じ)
	//======================================================================================
	namespace StandardPBR
	{
		// 値の並び(Material::values の添え字)
		enum EParam : uint32_t
		{
			BASE_COLOR = 0,		// 基本色(アルベドテクスチャに掛ける)
			METALLIC,			// 金属度(ORM の B に掛ける)
			ROUGHNESS,			// 粗さ(ORM の G に掛ける)
			EMISSIVE,			// 発光(エミッシブテクスチャに掛ける)
			PARAM_COUNT
		};

		// テクスチャの並び(Material::textures の添え字)
		enum ETexture : uint32_t
		{
			BASE_COLOR_TEX = 0,	// アルベド
			META_ROUGH_TEX,		// メタリック・ラフネス(ORM)
			EMISSIVE_TEX,		// エミッシブ
			NORMAL_TEX,			// 法線
			TEXTURE_COUNT
		};

		/// <summary>
		/// StandardPBR の型紙
		/// </summary>
		/// <returns>型紙(プログラムが終わるまで有効)</returns>
		const MaterialTemplate& GetTemplate();
	}

	namespace MaterialTemplates
	{
		/// <summary>
		/// ID から型紙を引く
		/// </summary>
		/// <param name="a_guid">型紙の ID</param>
		/// <returns>型紙。知らない ID なら nullptr</returns>
		const MaterialTemplate* Find(const Core::GUID& a_guid);

		/// <summary>
		/// 組み込みの型紙の一覧(エディターで選ぶとき用)
		/// </summary>
		/// <returns>型紙の一覧</returns>
		std::span<const MaterialTemplate* const> GetAll();
	}
}
