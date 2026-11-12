#include "AnimatorIO.h"

#include "../Animator.h"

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
