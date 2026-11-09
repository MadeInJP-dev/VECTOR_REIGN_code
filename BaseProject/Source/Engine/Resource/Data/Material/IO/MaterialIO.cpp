#include "MaterialIO.h"
#include "Engine/Resource/Common/ArchiveIO.h"

namespace Engine::Resource::MaterialIO
{
	namespace
	{
		// 種別の拡張子の残り(.ojmtrl / .obmtrl)
		constexpr const char* EXTENSION = "mtrl";
	}

	Material Read(const std::string& a_path)
	{
		Material _material = {};
		bool _isCurrent = false;
		ArchiveIO::Open(Persistence::Archive::EMode::Load, a_path, EXTENSION,
			[&](Persistence::Archive& a_ar) { _isCurrent = _material.Archive(a_ar); });

		// 形式の印が無いのは型紙を持つ前の形(2026-11 に移し替え済み)。既定のまま返す
		if (!_isCurrent)
		{
			ENGINE_WARNING("[Material] 古い形のマテリアルなので読めません : %s", a_path.c_str());
			_material = Material();
		}
		return _material;
	}

	void Write(const std::string& a_path, Material& a_material)
	{
		ArchiveIO::Write(a_path, EXTENSION, a_material);
	}
}
