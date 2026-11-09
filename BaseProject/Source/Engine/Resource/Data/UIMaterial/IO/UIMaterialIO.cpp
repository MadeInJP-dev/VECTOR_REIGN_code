#include "UIMaterialIO.h"
#include "Engine/Resource/Manager/AssetDatabase/AssetDatabase.h"
#include "Engine/Resource/Common/ArchiveIO.h"

namespace Engine::Resource::UIMaterialIO
{
	namespace
	{
		// 種別の拡張子の残り(.ojuimat / .obuimat)
		constexpr const char* EXTENSION = "uimat";
	}

	UIMaterial Read(const std::string& a_path)
	{
		return ArchiveIO::Read<UIMaterial>(a_path, EXTENSION);
	}

	void Write(const std::string& a_path, UIMaterial& a_material)
	{
		ArchiveIO::Write(a_path, EXTENSION, a_material);
	}

	void Create(AssetDatabase& a_assetDB, const std::string& a_path, const std::string& a_name)
	{
		// ディレクトリ
		static const std::string ASSET_DIR = "Asset/UIMaterial/";
		auto _basePath = ASSET_DIR + a_path + "/" + a_name;

		// すでにないかチェック
		Core::GUID _checkGUID = a_assetDB.GetGUIDFromFilePath(_basePath);
		if (_checkGUID != Core::DEFAULT_GUID)
		{
			ENGINE_LOG("すでに作成済みのUIマテリアルです : %s", _basePath.c_str());
			return;
		}

		// 書き出すだけでよい。
		// メタファイルとGUIDは、AssetDatabase の監視が新しいファイルを見つけて用意する
		UIMaterial _material(a_name);
		Write(_basePath, _material);
	}
}
