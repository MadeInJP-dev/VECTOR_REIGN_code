#include "AnimatorIO.h"

#include "../Animator.h"
#include "Engine/Resource/Manager/ResourceManager/ResourceManager.h"
#include "Engine/Resource/Manager/AssetDatabase/AssetDatabase.h"

namespace Engine::Graphics::Animation::AnimatorIO
{
	Animator Read(const std::string& a_path, Persistence::Archive::EArchiveFormat a_format)
	{
		Animator _animator;
		Persistence::Archive _ar(
			Persistence::Archive::EMode::Load,
			Core::File::GetDirFromPath(a_path),
			Core::File::GetFileNameWithoutExtension(a_path),
			EXTENSION,
			a_format);
		_animator.Archive(_ar);
		return _animator;
	}

	void Write(const std::string& a_path, Animator& a_rAnimator, const Resource::ResourceManager& a_resourceManager)
	{
		a_rAnimator.SyncAnimationIDs(a_resourceManager);
		WriteRaw(a_path, a_rAnimator);
	}

	void Create(Resource::ResourceManager& a_rResourceManager, const std::string& a_path, const std::string& a_name)
	{
		static const std::string ASSET_DIR = "Asset/StateMachine/";
		const std::string _basePath = ASSET_DIR + a_path + "/" + a_name;

		// すでにないかチェック(旧形式の同名ファイルとは拡張子で見分ける)
		if (a_rResourceManager.RefAssetDatabase().GetGUIDFromFilePath(_basePath + ".ojanim").IsValid())
		{
			ENGINE_LOG("すでに作成されたアニメーターです : %s", _basePath.c_str());
			return;
		}

		Animator _animator;
		_animator.SetName(a_name);
		_animator.AddLayer("Base");
		WriteRaw(_basePath, _animator);
	}

	void WriteRaw(const std::string& a_path, Animator& a_rAnimator)
	{
		Persistence::Archive _ar(
			Persistence::Archive::EMode::Save,
			Core::File::GetDirFromPath(a_path),
			Core::File::GetFileNameWithoutExtension(a_path),
			EXTENSION);
		a_rAnimator.Archive(_ar);
	}
}
