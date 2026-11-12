#pragma once
//==========================================================================================
//
// ResourceManager が持つリソースの型の一覧と、型からアセットの種別を引く表
//
// 型を足すときは、ここの AssetTraits と ManagedResourceTypes に足す
// (種別の表 ASSET_TYPE_INFOS、Internal/ResourceReaders.h の ResourceReader の特殊化、
// ResourceManager.cpp の BuildIntoSlot の実体化も要る)。
// ResourceManager の管理データ・解放・片付け・型を知らないままの読み込みは、
// どれもこの一覧から作られるので、ほかを直す必要はない
//
// 各リソースの型が見えている必要があるので、ResourceManager.h の中から読む
//
//==========================================================================================
#include "Engine/Resource/Common/AssetType.h"

namespace Engine::Resource
{
	//------------------------------------------------------------------------------------------
	// 型 → アセットの種別
	//------------------------------------------------------------------------------------------
	template<> struct AssetTraits<Model>			{ static constexpr EAssetType TYPE = EAssetType::Model; };
	template<> struct AssetTraits<Mesh>				{ static constexpr EAssetType TYPE = EAssetType::Mesh; };
	template<> struct AssetTraits<Material>			{ static constexpr EAssetType TYPE = EAssetType::Material; };
	template<> struct AssetTraits<AnimationData>	{ static constexpr EAssetType TYPE = EAssetType::Animation; };
	template<> struct AssetTraits<AnimatorAsset>	{ static constexpr EAssetType TYPE = EAssetType::AnimatorAsset; };
	template<> struct AssetTraits<ParticlesAsset>	{ static constexpr EAssetType TYPE = EAssetType::ParticlesAsset; };
	template<> struct AssetTraits<Texture>			{ static constexpr EAssetType TYPE = EAssetType::Texture; };
	template<> struct AssetTraits<Shader>			{ static constexpr EAssetType TYPE = EAssetType::Shader; };
	template<> struct AssetTraits<Prefab>			{ static constexpr EAssetType TYPE = EAssetType::Prefab; };
	template<> struct AssetTraits<EffectPrefab>		{ static constexpr EAssetType TYPE = EAssetType::EffectPrefab; };
	template<> struct AssetTraits<Sound>			{ static constexpr EAssetType TYPE = EAssetType::Sound; };
	template<> struct AssetTraits<EffectAsset>		{ static constexpr EAssetType TYPE = EAssetType::EffectAsset; };
	template<> struct AssetTraits<Font>				{ static constexpr EAssetType TYPE = EAssetType::Font; };
	template<> struct AssetTraits<UIMaterial>		{ static constexpr EAssetType TYPE = EAssetType::UIMaterial; };
	template<> struct AssetTraits<UIPreset>			{ static constexpr EAssetType TYPE = EAssetType::UIPreset; };
	template<> struct AssetTraits<Graphics::Animation::Animator>
	{
		static constexpr EAssetType TYPE = EAssetType::Animator;
	};
	template<> struct AssetTraits<Graphics::Pipeline::RenderingPipelineAsset>
	{
		static constexpr EAssetType TYPE = EAssetType::RenderingPipelineAsset;
	};

	//------------------------------------------------------------------------------------------
	// 型の並び
	//------------------------------------------------------------------------------------------
	template<typename... Ts>
	struct TypeList {};

	/// <summary>
	/// 並びの型ごとに a_func(std::type_identity&lt;T&gt;{}) を呼ぶ
	/// </summary>
	/// <remarks>受け側は using T = typename decltype(a_tag)::type; で型を取り出す</remarks>
	template<typename... Ts, typename Func>
	constexpr void ForEachType(TypeList<Ts...> /*a_list*/, Func&& a_func)
	{
		(a_func(std::type_identity<Ts>{}), ...);
	}

	//------------------------------------------------------------------------------------------
	// ResourceManager が持つ型
	//
	// 並びはそのまま解放と片付けの順番になる : 中に他のリソースを持つもの(持ち主)を先に置く。
	// 持ち主の後始末(Release)が持っているものに触っても、まだ生きているように
	//
	//   エフェクト・プレハブ・パーティクル・アニメーター : モデルやテクスチャを持つ
	//   フォント・UIマテリアル : テクスチャを持つ
	//   モデル : メッシュ・マテリアル・アニメーションを持つ
	//   マテリアル : テクスチャを持つ
	//   サウンド : AudioEngine より先に消すこと(ResourceManager::Release の中で必ず消える)
	//------------------------------------------------------------------------------------------
	using ManagedResourceTypes = TypeList<
		EffectAsset,
		Prefab,
		EffectPrefab,
		ParticlesAsset,
		AnimatorAsset,
		Graphics::Animation::Animator,
		Font,
		UIMaterial,
		UIPreset,
		Model,
		Material,
		Mesh,
		AnimationData,
		Texture,
		Shader,
		Sound,
		Graphics::Pipeline::RenderingPipelineAsset
	>;
}
