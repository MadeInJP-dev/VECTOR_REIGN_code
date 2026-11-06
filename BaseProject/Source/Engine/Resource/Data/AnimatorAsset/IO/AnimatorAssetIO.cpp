#include "AnimatorAssetIO.h"
#include "../../../Data/AnimatorAsset/AnimatorAsset.h"
#include "../../../Manager/AssetDatabase/AssetDatabase.h"
#include "../../../Manager/ResourceManager/ResourceManager.h"
#include "../../../Common/ArchiveIO.h"

namespace Engine::Resource::AnimatorAssetIO
{
	namespace
	{
		// 種別の拡張子の残り(.ojstet / .obstet)
		constexpr const char* EXTENSION = "stet";
	}

	AnimatorAsset Read(const std::string& a_path)
	{
		return ArchiveIO::Read<AnimatorAsset>(a_path, EXTENSION);
	}

	void Write(const std::string& a_path, AnimatorAsset& a_animator, const ResourceManager& a_resourceManager)
	{
		a_animator.SyncAnimationGUIDs(a_resourceManager);
		ArchiveIO::Write(a_path, EXTENSION, a_animator);
	}

	void Create(ResourceManager& a_resourceManager, const std::string& a_path, const std::string& a_name)
	{
		static const std::string ASSET_DIR = "Asset/StateMachine/";
		auto _basePath = ASSET_DIR + a_path + "/" + a_name;

		// すでにないかチェック
		Core::GUID _checkGUID = a_resourceManager.RefAssetDatabase().GetGUIDFromFilePath(_basePath);
		if (_checkGUID != Core::DEFAULT_GUID)
		{
			ENGINE_LOG("すでに作成されたアニメーターです : %s", _basePath.c_str());
			return;
		}

		AnimatorAsset _animator = {};
		_animator.SetName(a_name);
		Write(_basePath, _animator, a_resourceManager);
	}
}
