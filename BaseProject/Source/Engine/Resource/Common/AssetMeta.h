#pragma once

#include "AssetType.h"

namespace Engine::Resource
{
	//------------------------------------------------------------------------------------------
	// メタファイルの形式のバージョン
	//
	//   1 : 拡張子を除いた名前で1つ(Sand.assetmeta)。"Version" の欄が無い。
	//       同じ名前の別種のファイル(Sand.gltf と sand.png)が1件にまとめられてしまう
	//   2 : 元ファイル1つに1つ(Sand.gltf.assetmeta)。種別ごとに別のアセットになる。
	//       変換で出来たファイル(.ob* / .oj* / .dds / .cso)は別のアセットにせず files に並べる
	//
	// 1 のメタファイルは、起動時に GUID を保ったまま 2 へ書き直す(AssetDatabase)
	//------------------------------------------------------------------------------------------
	constexpr int ASSET_META_VERSION = 2;

	/// <summary>
	/// アセットに付与するメタファイルの中身(データだけ)
	/// </summary>
	/// <remarks>
	/// 読み書きは AssetMetaIO の関数が受け持つ。ここには振る舞いを置かない
	/// </remarks>
	struct AssetMeta
	{
		int								version = ASSET_META_VERSION;		// 形式のバージョン
		Core::GUID						guid = {};							// 自身のGUID
		EAssetType						type = EAssetType::Unknown;			// 自身が所属するアセットタイプ

		std::string						sourceExtension = "";				// 元ファイルの拡張子(メタファイルの名前にも入る)
		std::vector<std::string>		files = {};							// 持っているファイルの拡張子(元ファイルと、変換で出来たもの)

		std::vector<Core::GUID>			dependenceAssetGUIDs = {};			// 自身が依存しているアセットたち(読み書きするだけで、今は埋める所が無い)
		std::string						importSettings = "";				// インポート設定(JSON の文字列のまま預かる。読み書きするだけで、今は使う所が無い)
		std::string						sourceHash = "";					// 元ファイルのハッシュ(変換したときに書く。今は空)
	};
}
