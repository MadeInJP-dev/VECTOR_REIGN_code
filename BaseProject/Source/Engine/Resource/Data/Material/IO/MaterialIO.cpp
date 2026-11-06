#include "MaterialIO.h"
#include "../../../Common/ArchiveIO.h"

namespace Engine::Resource::MaterialIO
{
	namespace
	{
		// 種別の拡張子の残り(.ojmtrl / .obmtrl)
		constexpr const char* EXTENSION = "mtrl";
	}

	Material Read(const std::string& a_path)
	{
		return ArchiveIO::Read<Material>(a_path, EXTENSION);
	}

	void Write(const std::string& a_path, Material& a_material)
	{
		ArchiveIO::Write(a_path, EXTENSION, a_material);
	}
}
