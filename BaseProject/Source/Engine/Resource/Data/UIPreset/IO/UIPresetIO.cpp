#include "UIPresetIO.h"
#include "Engine/Resource/Manager/AssetDatabase/AssetDatabase.h"
#include "Engine/Resource/Common/ArchiveIO.h"

namespace Engine::Resource::UIPresetIO
{
	namespace
	{
		// 種別の拡張子の残り(.ojuipreset / .obuipreset)
		constexpr const char* EXTENSION = "uipreset";
	}

	UIPreset Read(const std::string& a_path)
	{
		return ArchiveIO::Read<UIPreset>(a_path, EXTENSION);
	}

	void Write(const std::string& a_path, UIPreset& a_preset)
	{
		ArchiveIO::Write(a_path, EXTENSION, a_preset);
		a_preset.isDirty = false;
	}

	Core::GUID Create(
		AssetDatabase& a_assetDB,
		const std::string& a_path,
		const std::string& a_name,
		const std::string& a_decorationJson)
	{
		const std::string _basePath = a_path.empty()
			? std::string(ASSET_DIR) + a_name
			: std::string(ASSET_DIR) + a_path + "/" + a_name;

		// すでにないかチェック
		const Core::GUID _checkGUID = a_assetDB.GetGUIDFromFilePath(_basePath);
		if (_checkGUID != Core::DEFAULT_GUID)
		{
			ENGINE_LOG("すでに作成済みのUIプリセットです : %s", _basePath.c_str());
			return _checkGUID;
		}

		// 飾りから作るときは、作ったその場で GUID を飾りへ書くので先に発行する
		const Core::GUID _guid = a_assetDB.AddMetaData(_basePath, EAssetType::UIPreset);

		UIPreset _preset(a_name);
		_preset.decorationJson = a_decorationJson;
		Write(_basePath, _preset);
		return _guid;
	}
}
