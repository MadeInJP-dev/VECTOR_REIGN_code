#include "EffectPrefabIO.h"
#include "Engine/Resource/Data/EffectPrefab/EffectPrefab.h"
#include "Engine/Resource/Data/Prefab/IO/PrefabIO.h"

#include "Engine/ECS/World/World.h"

#include "Engine/Resource/Manager/AssetDatabase/AssetDatabase.h"
#include "Engine/Resource/Common/ArchiveIO.h"

namespace Engine::Resource::EffectPrefabIO
{
	namespace
	{
		// 種別の拡張子の残り。Prefab の "prfb" と分けて、別の型として扱わせる
		constexpr const char* EXTENSION = "efprfb";
	}

	EffectPrefab Read(const std::string& a_path, ECS::World* a_pWorld)
	{
		EffectPrefab _effectPrefab;

		// 空のまま返すと、実体化しても何も出ず、保存するとアセットが消える。黙らずに知らせる
		if (!a_pWorld)
		{
			ENGINE_WARNING("[EffectPrefab] ワールドが無いので読み込めませんでした : %s", a_path.c_str());
			return _effectPrefab;
		}

		// 形式は起動設定任せ(JSON を読む設定なら .oj があればそちらを読む)
		ArchiveIO::Open(Persistence::Archive::EMode::Load, a_path, EXTENSION,
			[&](Persistence::Archive& a_ar) { _effectPrefab.Archive(a_ar, a_pWorld); });
		return _effectPrefab;
	}

	void Write(const std::string& a_path, EffectPrefab& a_effectPrefab, ECS::World* a_pWorld)
	{
		// ワールドが無いとコンポーネント名が引けず、中身の無いものを書き出してしまう。
		// 書き出し先は既存のアセットなので、それは中身の消去になる(Prefab と同じ理由)
		if (!a_pWorld)
		{
			ENGINE_WARNING("[EffectPrefab] ワールドが無いので保存しません(中身が消えるため) : %s", a_path.c_str());
			return;
		}

		PrefabIO::CreateDirectoryOf(a_path);
		ArchiveIO::Open(Persistence::Archive::EMode::Save, a_path, EXTENSION,
			[&](Persistence::Archive& a_ar) { a_effectPrefab.Archive(a_ar, a_pWorld); });
	}

	void Create(AssetDatabase& a_assetDB, ECS::World* a_pWorld, const std::string& a_path, const std::string& a_name)
	{
		const std::string _basePath = std::string(ASSET_DIR) + a_path + "/" + a_name;

		// すでに存在するなら作らない
		if (a_assetDB.GetGUIDFromFilePath(_basePath) != Core::DEFAULT_GUID)
		{
			ENGINE_LOG("すでに作成されたエフェクトプレハブです : %s", _basePath.c_str());
			return;
		}

		// 書き出すだけでよい。メタファイルとGUIDは AssetDatabase の監視が用意する
		EffectPrefab _effectPrefab;
		Write(_basePath, _effectPrefab, a_pWorld);
	}
}
