#include "AnimationIO.h"
#include "../../../Common/ArchiveIO.h"

namespace Engine::Resource::AnimationIO
{
	namespace
	{
		// 種別の拡張子の残り(.ojanim / .obanim)
		constexpr const char* EXTENSION = "anim";
	}

	AnimationData Read(const std::string& a_path)
	{
		return ArchiveIO::Read<AnimationData>(a_path, EXTENSION);
	}

	void Write(const std::string& a_path, AnimationData& a_animation)
	{
		ArchiveIO::Write(a_path, EXTENSION, a_animation);
	}
}
