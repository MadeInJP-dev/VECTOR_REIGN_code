#include "MeshIO.h"
#include "../../../Common/ArchiveIO.h"

namespace Engine::Resource::MeshIO
{
	namespace
	{
		// 種別の拡張子の残り(.ojmesh / .obmesh)
		constexpr const char* EXTENSION = "mesh";
	}

	Mesh Read(const std::string& a_path)
	{
		return ArchiveIO::Read<Mesh>(a_path, EXTENSION);
	}

	void Write(const std::string& a_path, Mesh& a_mesh)
	{
		ArchiveIO::Write(a_path, EXTENSION, a_mesh);
	}
}
