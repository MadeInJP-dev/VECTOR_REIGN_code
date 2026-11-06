#pragma once

#include "AssetType.h"

namespace Engine::Resource
{
	/// <summary>
	/// アセットに付与するメタファイル
	/// </summary>
	class AssetMeta
	{
	public:


	private:

		// アセットメタに書くデータ
		Core::GUID m_guid;				// 自身のGUID
		EAssetType m_type;				// 自身が所属するアセットタイプ

		std::vector<Core::GUID> m_dependenceAssetGUID = {};		// 自身が依存しているアセットたち
	};
}