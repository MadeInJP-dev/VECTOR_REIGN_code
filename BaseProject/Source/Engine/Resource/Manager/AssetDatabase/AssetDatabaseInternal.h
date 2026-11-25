#pragma once

#include "AssetDatabase.h"
#include "AssetMetaIO.h"

//==========================================================================================
// AssetDatabase の .cpp どうしで使い回す小さな関数(パスの扱いとメタファイルの名前)
// (AssetDatabase.cpp / AssetDatabaseWatch.cpp に分けてある)
//==========================================================================================
namespace Engine::Resource::AssetDatabaseInternal
{
	//----------------------------------------------------------------------
	// パスを小文字化する
	//----------------------------------------------------------------------
	// Windowsのファイルシステムは大文字小文字を区別しないので、
	// 「同じファイルを指しているか」を文字列で判定したいときはこれを通す。
	// 表示や実際のファイル操作には元の綴りを使うこと。
	//----------------------------------------------------------------------
	inline std::string ToLowerPath(const std::string& a_path)
	{
		std::string _result = a_path;
		std::transform(_result.begin(), _result.end(), _result.begin(),
			[](unsigned char a_c) { return static_cast<char>(std::tolower(a_c)); });

		return _result;
	}

	// 種別ごとの一覧の添え字
	constexpr size_t TypeIndex(EAssetType a_type)
	{
		return static_cast<size_t>(a_type);
	}

	// 拡張子を外したベースパスを、区切り "/" の正規化した形で作る
	inline std::string MakeBasePath(const std::filesystem::path& a_filePath)
	{
		const std::filesystem::path _basePath = a_filePath.parent_path() / a_filePath.stem();
		return _basePath.lexically_normal().generic_string();
	}

	// アセット1件を見分けるキー : 小文字化したベースパスと種別
	// 同じ名前でも種別が違えば別のアセット(Sand.gltf と sand.png)。
	// Windows は大文字小文字を区別しないので、ベースパスは小文字にそろえる
	inline std::string MakeAssetKey(const std::string& a_basePath, EAssetType a_type)
	{
		return ToLowerPath(a_basePath) + "|" + GetAssetTypeName(a_type);
	}

	// アセットのメタファイルのパス
	inline std::filesystem::path MetaPathOf(const AssetProperty& a_prop)
	{
		return AssetMetaIO::MakeMetaPath(a_prop.filePath, a_prop.sourceExtension);
	}

	// 同じファイルを指すパスか(大文字小文字は見ない)
	// 戻り値 : 同じなら true
	inline bool IsSamePath(const std::filesystem::path& a_lhs, const std::filesystem::path& a_rhs)
	{
		return ToLowerPath(a_lhs.lexically_normal().generic_string()) == ToLowerPath(a_rhs.lexically_normal().generic_string());
	}

	// 拡張子の並びから、実体があってその種別の拡張子のものだけを残す
	// 種別の違う拡張子は落とす(そのまま載せると読めないアセットが出来る)
	inline std::vector<std::string> FilterExisting(const std::string& a_basePath, EAssetType a_type, const std::vector<std::string>& a_extensions)
	{
		std::vector<std::string> _result = {};
		for (const auto& _ext : a_extensions)
		{
			if (FindAssetTypeByExtension(_ext) != a_type) continue;
			if (std::find(_result.begin(), _result.end(), _ext) != _result.end()) continue;

			std::error_code _ec;
			if (!std::filesystem::exists(a_basePath + _ext, _ec)) continue;

			_result.push_back(_ext);
		}
		return _result;
	}

	// 前のメタファイルを消す(名前が変わったとき)。今書いたものと同じファイルなら消さない
	inline bool RemoveOldMeta(const std::filesystem::path& a_oldPath, const std::filesystem::path& a_newPath)
	{
		if (a_oldPath.empty() || IsSamePath(a_oldPath, a_newPath)) return false;

		std::error_code _ec;
		return std::filesystem::remove(a_oldPath, _ec);
	}
}
