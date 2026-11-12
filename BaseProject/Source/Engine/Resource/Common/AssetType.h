#pragma once
//==========================================================================================
//
// アセットの種別と、種別ごとの決まりごとの表
//
// 種別を足すときは次の3か所だけを直す。
//   1) EAssetType に足す(Count の手前)
//   2) 下の ASSET_TYPE_INFOS に1行足す(並びは EAssetType と同じ)
//   3) ResourceManager が持つ種別なら ResourceTypeList.h の型の一覧と AssetTraits に足す
//
// メタファイルには種別を名前(文字列)で書く。enum の番号で書くと、
// 並びを変えたときに古いメタファイルが別の種別として読まれてしまうため
//
//==========================================================================================
namespace Engine::Resource
{
	/// <summary>
	/// アセットの種別
	/// </summary>
	enum class EAssetType : uint8_t
	{
		Unknown = 0,				// 扱えない・種別の分からないもの

		Model,						// モデル(.gltf / .obmdl)
		Mesh,						// メッシュ(モデルの中だけ。ファイルは持たない)
		Material,					// マテリアル(モデルの中のものと、マテリアルアセットのファイル)
		Animation,					// アニメーション(モデルの中だけ。ファイルは持たない)
		AnimatorAsset,				// アニメーター(アニメ用のステートマシン)。旧形式。Animator へ移し終えたら消す
		Animator,					// アニメーター(レイヤーを持つ新しい形式。Engine::Graphics::Animation::Animator)
		ParticlesAsset,				// パーティクル
		Texture,					// テクスチャ
		Shader,						// シェーダー
		Scene,						// シーン
		Prefab,						// プレハブ
		EffectPrefab,				// エフェクトプレハブ(炊いたら時間で消える大きな演出)
		Sound,						// サウンド
		EffectAsset,				// エフェクト(パーティクル+メッシュをまとめたもの)
		RenderingPipelineAsset,		// レンダリングパイプライン(レンダーグラフの設計図)
		Font,						// フォント
		UIMaterial,					// UIマテリアル(UIに掛ける効果)
		UIPreset,					// UIプリセット(飾りの見た目)
		ObjectPrefab,				// オブジェクトのプレハブ(GameObject の部分木。エディターで置くときに写す)

		Count
	};

	/// <summary>
	/// 種別ごとの決まりごと
	/// </summary>
	struct AssetTypeInfo
	{
		EAssetType	type = EAssetType::Unknown;

		// メタファイルに書く名前・画面に出す名前
		const char*	name = "";

		// 優先して読む独自形式(前方一致)。パスを返すときはこの並びの順に探す
		std::span<const std::string_view>	priorExtensions = {};

		// そのほかの拡張子(完全一致)。優先するものが無いときに、持っている順に探す
		std::span<const std::string_view>	extensions = {};

		// 型を知らないままの読み込み(ResourceManager::RequestLoadByGUID)で、ジョブへ流してよいか。
		// ほかの場所で非同期に読まれていて、ワーカーから読んでも大丈夫と分かっている種別だけ
		bool	isAsyncLoad = false;

		// シーンの切れ目(ResourceManager::SweepUnusedAll)で、誰も持っていなければ片付けるか。
		// ResourceManager が持つ種別でだけ意味がある
		bool	isSweepable = false;
	};

	namespace Internal
	{
		// ---- 種別ごとの拡張子 ----
		inline constexpr std::string_view MODEL_PRIOR_EXT[]			= { ".obmdl", ".ojmdl" };
		inline constexpr std::string_view MODEL_EXT[]				= { ".gltf" };
		inline constexpr std::string_view MATERIAL_PRIOR_EXT[]		= { ".obmtrl", ".ojmtrl" };
		inline constexpr std::string_view ANIMATOR_PRIOR_EXT[]		= { ".obstet", ".ojstet" };
		inline constexpr std::string_view LAYERED_ANIMATOR_PRIOR_EXT[]	= { ".obanim", ".ojanim" };
		inline constexpr std::string_view PARTICLES_PRIOR_EXT[]		= { ".obptic", ".ojptic" };
		inline constexpr std::string_view TEXTURE_EXT[]				= { ".png", ".jpg", ".tga", ".dds" };
		inline constexpr std::string_view SHADER_EXT[]				= { ".hlsl", ".cso" };
		inline constexpr std::string_view SCENE_EXT[]				= { ".ojscene", ".obscene" };
		inline constexpr std::string_view PREFAB_EXT[]				= { ".ojprfb", ".obprfb" };
		inline constexpr std::string_view EFFECT_PREFAB_EXT[]		= { ".ojefprfb", ".obefprfb" };
		inline constexpr std::string_view SOUND_EXT[]				= { ".wav" };
		inline constexpr std::string_view EFFECT_ASSET_EXT[]		= { ".ojeffect", ".obeffect" };
		inline constexpr std::string_view PIPELINE_EXT[]			= { ".ojrpipe", ".obrpipe" };
		inline constexpr std::string_view FONT_EXT[]				= { ".ttf", ".otf", ".ttc" };
		inline constexpr std::string_view UI_MATERIAL_EXT[]			= { ".ojuimat", ".obuimat" };
		inline constexpr std::string_view UI_PRESET_EXT[]			= { ".ojuipreset", ".obuipreset" };
		inline constexpr std::string_view OBJECT_PREFAB_EXT[]		= { ".ojobjprfb" };	// 置くのはエディターだけなので JSON だけ
	}

	//------------------------------------------------------------------------------------------
	// 種別の表 : 並びは EAssetType と同じ(下の static_assert で確かめる)
	//
	// ・.fbx / .obj は ModelIO::Import が読めないので載せない
	// ・Shader / Sound / RenderingPipelineAsset は今まで片付けてこなかったので isSweepable を偽のままにしてある
	//   (シェーダーはパスの構築時に引くだけで、持ち主の居ない時間帯がある)
	//------------------------------------------------------------------------------------------
	inline constexpr AssetTypeInfo ASSET_TYPE_INFOS[] =
	{
		//  種別									名前							優先する拡張子					そのほかの拡張子				非同期	片付け
		{ EAssetType::Unknown,					"Unknown",					{},								{},								false,	false },
		{ EAssetType::Model,					"Model",					Internal::MODEL_PRIOR_EXT,		Internal::MODEL_EXT,			true,	true  },
		{ EAssetType::Mesh,						"Mesh",						{},								{},								false,	true  },
		{ EAssetType::Material,					"Material",					Internal::MATERIAL_PRIOR_EXT,	{},								false,	true  },
		{ EAssetType::Animation,				"Animation",				{},								{},								false,	true  },
		{ EAssetType::AnimatorAsset,			"AnimatorAsset",			Internal::ANIMATOR_PRIOR_EXT,	{},								false,	true  },
		{ EAssetType::Animator,				"Animator",					Internal::LAYERED_ANIMATOR_PRIOR_EXT,	{},						false,	true  },
		{ EAssetType::ParticlesAsset,			"ParticlesAsset",			Internal::PARTICLES_PRIOR_EXT,	{},								false,	true  },
		{ EAssetType::Texture,					"Texture",					{},								Internal::TEXTURE_EXT,			true,	true  },
		{ EAssetType::Shader,					"Shader",					{},								Internal::SHADER_EXT,			false,	false },
		{ EAssetType::Scene,					"Scene",					{},								Internal::SCENE_EXT,			false,	false },
		{ EAssetType::Prefab,					"Prefab",					{},								Internal::PREFAB_EXT,			false,	true  },
		{ EAssetType::EffectPrefab,				"EffectPrefab",				{},								Internal::EFFECT_PREFAB_EXT,	false,	true  },
		{ EAssetType::Sound,					"Sound",					{},								Internal::SOUND_EXT,			false,	false },
		{ EAssetType::EffectAsset,				"EffectAsset",				{},								Internal::EFFECT_ASSET_EXT,		true,	true  },
		{ EAssetType::RenderingPipelineAsset,	"RenderingPipelineAsset",	{},								Internal::PIPELINE_EXT,			false,	false },
		{ EAssetType::Font,						"Font",						{},								Internal::FONT_EXT,				true,	true  },
		{ EAssetType::UIMaterial,				"UIMaterial",				{},								Internal::UI_MATERIAL_EXT,		false,	true  },
		{ EAssetType::UIPreset,					"UIPreset",					{},								Internal::UI_PRESET_EXT,		false,	true  },
		{ EAssetType::ObjectPrefab,				"ObjectPrefab",				{},								Internal::OBJECT_PREFAB_EXT,	false,	false },
	};

	namespace Internal
	{
		/// <summary>
		/// 表の並びが EAssetType と同じか
		/// </summary>
		/// <returns>同じなら true</returns>
		consteval bool IsAssetTypeTableOrdered()
		{
			if (std::size(ASSET_TYPE_INFOS) != static_cast<size_t>(EAssetType::Count)) return false;
			for (size_t _i = 0; _i < std::size(ASSET_TYPE_INFOS); ++_i)
			{
				if (static_cast<size_t>(ASSET_TYPE_INFOS[_i].type) != _i) return false;
			}
			return true;
		}
	}
	static_assert(Internal::IsAssetTypeTableOrdered(), "ASSET_TYPE_INFOS の並びを EAssetType と同じにすること");

	/// <summary>
	/// 種別の決まりごとを引く
	/// </summary>
	/// <param name="a_type">種別</param>
	/// <returns>表の1行(範囲外なら Unknown の行)</returns>
	constexpr const AssetTypeInfo& GetAssetTypeInfo(EAssetType a_type)
	{
		const size_t _index = static_cast<size_t>(a_type);
		return _index < std::size(ASSET_TYPE_INFOS) ? ASSET_TYPE_INFOS[_index] : ASSET_TYPE_INFOS[0];
	}

	/// <summary>
	/// 種別の名前を引く(メタファイルに書く名前・ログや画面に出す名前)
	/// </summary>
	/// <param name="a_type">種別</param>
	/// <returns>名前(範囲外なら "Unknown")</returns>
	constexpr const char* GetAssetTypeName(EAssetType a_type)
	{
		return GetAssetTypeInfo(a_type).name;
	}

	/// <summary>
	/// 扱える種別の一覧(Unknown を除く)。画面の一覧などで回すためのもの
	/// </summary>
	/// <returns>表の Unknown より後ろ</returns>
	constexpr std::span<const AssetTypeInfo> GetAssetTypeInfos()
	{
		return std::span<const AssetTypeInfo>(ASSET_TYPE_INFOS).subspan(1);
	}

	/// <summary>
	/// 名前から種別を引く(メタファイルの "Type" を読むとき)
	/// </summary>
	/// <param name="a_name">種別の名前</param>
	/// <returns>見つからなければ Unknown</returns>
	inline EAssetType FindAssetTypeByName(std::string_view a_name)
	{
		for (const AssetTypeInfo& _info : GetAssetTypeInfos())
		{
			if (a_name == _info.name) return _info.type;
		}
		return EAssetType::Unknown;
	}

	/// <summary>
	/// 拡張子から種別を引く
	/// </summary>
	/// <param name="a_extension">拡張子(".png" のようにドットから)</param>
	/// <returns>扱えない拡張子なら Unknown</returns>
	inline EAssetType FindAssetTypeByExtension(std::string_view a_extension)
	{
		if (a_extension.empty()) return EAssetType::Unknown;

		for (const AssetTypeInfo& _info : GetAssetTypeInfos())
		{
			for (std::string_view _ext : _info.extensions)
			{
				if (a_extension == _ext) return _info.type;
			}
			for (std::string_view _ext : _info.priorExtensions)
			{
				if (a_extension.starts_with(_ext)) return _info.type;
			}
		}
		return EAssetType::Unknown;
	}

	/// <summary>
	/// C++ の型からアセットの種別を引く。特殊化は ResourceTypeList.h にある
	/// </summary>
	/// <remarks>
	/// 使い方 : AssetTraits&lt;Model&gt;::TYPE == EAssetType::Model
	/// 特殊化の無い型で使うとコンパイルが止まる
	/// </remarks>
	template<typename T>
	struct AssetTraits;
}
