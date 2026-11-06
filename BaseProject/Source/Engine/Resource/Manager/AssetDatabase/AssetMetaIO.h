#pragma once

#include "Engine/Resource/Common/AssetMeta.h"

//==========================================================================================
//
// メタファイル(.assetmeta)の読み書き
//
// メタファイルの名前は「元ファイルの名前 + .assetmeta」(Sand.gltf.assetmeta)。
// 古い形(Version 1 : Sand.assetmeta)も読めるが、書くのは今の形だけ。
// 中身の型 AssetMeta はデータだけを持ち、ファイルの扱いはすべてここに置く
//
//==========================================================================================
namespace Engine::Resource::AssetMetaIO
{
	// メタファイルの拡張子
	inline constexpr const char* META_EXTENSION = ".assetmeta";

	/// <summary>
	/// メタファイルの名前から分かること
	/// </summary>
	struct MetaFileName
	{
		std::string	basePath = "";			// 拡張子なしのベースパス(区切り "/")
		std::string	sourceExtension = "";	// 元ファイルの拡張子(Version 1 の名前なら空)
	};

	/// <summary>
	/// メタファイルを読む
	/// </summary>
	/// <param name="a_metaPath">メタファイルのパス</param>
	/// <returns>読めなければ空(無い・壊れている)。Version 1 なら version が 1 で sourceExtension は空</returns>
	std::optional<AssetMeta> Read(const std::filesystem::path& a_metaPath);

	/// <summary>
	/// メタファイルの中身を書く形の文字列にする(書き出しのパッケージでも使う)
	/// </summary>
	/// <param name="a_meta">中身</param>
	/// <returns>JSON の文字列</returns>
	std::string ToText(const AssetMeta& a_meta);

	/// <summary>
	/// メタファイルを書く。中身が今のファイルと同じなら書かない
	/// </summary>
	/// <param name="a_metaPath">メタファイルのパス</param>
	/// <param name="a_meta">中身</param>
	/// <returns>書いたら true</returns>
	bool Write(const std::filesystem::path& a_metaPath, const AssetMeta& a_meta);

	/// <summary>
	/// メタファイルのパスを作る
	/// </summary>
	/// <param name="a_basePath">拡張子なしのベースパス</param>
	/// <param name="a_sourceExtension">元ファイルの拡張子</param>
	/// <returns>ベースパス + 元ファイルの拡張子 + .assetmeta</returns>
	std::filesystem::path MakeMetaPath(const std::string& a_basePath, const std::string& a_sourceExtension);

	/// <summary>
	/// メタファイルの名前から、ベースパスと元ファイルの拡張子を読み取る
	/// </summary>
	/// <param name="a_metaPath">メタファイルのパス</param>
	/// <param name="a_version">中身に書いてあった形式のバージョン(1 なら名前に元ファイルの拡張子が無い)</param>
	/// <returns>読み取った名前</returns>
	MetaFileName ParseMetaPath(const std::filesystem::path& a_metaPath, int a_version);

	/// <summary>
	/// 持っているファイルから元ファイルの拡張子を選ぶ
	/// </summary>
	/// <remarks>
	/// 選ぶ順番 : 独自形式でない拡張子(.gltf / .png / .hlsl など。表の並びの順)
	///          → JSON の独自形式(.oj*) → バイナリの独自形式(.ob*)。
	/// 何も持っていなければ、その種別で最初に選ばれる拡張子を返す(先回りしてメタファイルを作るとき)
	/// </remarks>
	/// <param name="a_type">種別</param>
	/// <param name="a_extensions">持っているファイルの拡張子</param>
	/// <returns>元ファイルの拡張子(種別が扱えなければ空)</returns>
	std::string ChooseSourceExtension(EAssetType a_type, std::span<const std::string> a_extensions);
}
