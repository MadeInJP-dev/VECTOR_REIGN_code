#include "EffectAssetIO.h"
#include "Engine/Resource/Manager/AssetDatabase/AssetDatabase.h"
#include "Engine/Resource/Common/ArchiveIO.h"

namespace Engine::Resource::EffectAssetIO
{
	namespace
	{
		// 種別の拡張子の残り(.ojeffect / .obeffect)
		constexpr const char* EXTENSION = "effect";
	}

	EffectAsset Read(const std::string& a_path)
	{
		return ArchiveIO::Read<EffectAsset>(a_path, EXTENSION);
	}

	void Write(const std::string& a_path, EffectAsset& a_effect)
	{
		ArchiveIO::Write(a_path, EXTENSION, a_effect);
	}

	void Create(AssetDatabase& a_assetDB, const std::string& a_path, const std::string& a_name)
	{
		static const std::string ASSET_DIR = "Asset/Effect/";
		auto _basePath = ASSET_DIR + a_path + "/" + a_name;

		// すでにないかチェック
		Core::GUID _checkGUID = a_assetDB.GetGUIDFromFilePath(_basePath);
		if (_checkGUID != Core::DEFAULT_GUID)
		{
			ENGINE_LOG("すでに作成済みのエフェクトです : %s", _basePath.c_str());
			return;
		}

		EffectAsset _effect(a_name);
		Write(_basePath, _effect);
	}
}
