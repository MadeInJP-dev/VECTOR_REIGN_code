#include "ParticlesIO.h"
#include "Engine/Resource/Data/Particles/ParticlesAsset.h"
#include "Engine/Resource/Manager/AssetDatabase/AssetDatabase.h"
#include "Engine/Resource/Common/ArchiveIO.h"

namespace Engine::Resource::ParticlesAssetIO
{
	namespace
	{
		// 種別の拡張子の残り(.ojptic / .obptic)
		constexpr const char* EXTENSION = "ptic";
	}

	ParticlesAsset Read(const std::string& a_path)
	{
		ParticlesAsset _particles = ArchiveIO::Read<ParticlesAsset>(a_path, EXTENSION);
		_particles.Validate();
		return _particles;
	}

	void Write(const std::string& a_path, ParticlesAsset& a_particles)
	{
		ArchiveIO::Write(a_path, EXTENSION, a_particles);
	}

	void Create(AssetDatabase& a_assetDB, const std::string& a_path, const std::string& a_name)
	{
		static const std::string ASSET_DIR = "Asset/ParticlesAsset/";
		auto _basePath = ASSET_DIR + a_path +"/" + a_name;

		// すでにないかチェック
		Core::GUID _checkGUID = a_assetDB.GetGUIDFromFilePath(_basePath);
		if (_checkGUID != Core::DEFAULT_GUID)
		{
			ENGINE_LOG("すでに作成済みのパーティクルです : %s",_basePath.c_str());
			return;
		}

		ParticlesAsset _particles = {};
		_particles.Create(a_name);
		Write(_basePath, _particles);
	}
}
