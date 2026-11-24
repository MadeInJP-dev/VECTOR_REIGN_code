#pragma once
//==========================================================================================
//
// AssetDatabase が配るデータの型
//
// アセットデータベース本体を読まずに「選択中のアセット」などを持てるように分けてある。
// ここには振る舞いを持たない構造体だけを置く
//
//==========================================================================================
#include "Engine/Resource/Common/AssetType.h"

namespace Engine::Resource
{
	/// <summary>
	/// アセット一つ当たりの情報 : メタ情報データ
	/// (種別ごとの拡張子は種別の表 ASSET_TYPE_INFOS が持つ)
	/// </summary>
	struct AssetProperty
	{
		// アセットで変わらない情報
		EAssetType type = EAssetType::Unknown;				// アセットの種別
		Core::GUID guid = {};								// GUID
		std::string fileName = "";							// ファイル名
		std::string filePath = "";							// 拡張子なしのベースパス
		std::string sourceExtension = "";					// 元ファイルの拡張子(メタファイルの名前に入る)

		std::vector<std::string> extensionsVec = {};		// アセットが持っている拡張子
	};

	/// <summary>アセットの階層構造用ノード</summary>
	struct AssetNode
	{
		std::map<std::string, AssetNode> children;
		std::vector<AssetProperty*> assets;

		/// <summary>リセット</summary>
		void Clear()
		{
			children.clear();
			assets.clear();
		}
	};
}
