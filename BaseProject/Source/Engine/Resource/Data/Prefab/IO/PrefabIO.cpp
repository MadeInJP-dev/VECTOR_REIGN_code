#include "PrefabIO.h"
#include "../Prefab.h"

#include "../../../../ECS/World/World.h"
#include "../../../../Scene/SceneManager/SceneManager.h"

#include "../../../Manager/AssetDatabase/AssetDatabase.h"
#include "../../../Common/ArchiveIO.h"

namespace Engine::Resource::PrefabIO
{
	namespace
	{
		// 種別の拡張子の残り(.ojprfb / .obprfb)
		constexpr const char* EXTENSION = "prfb";
	}

	Prefab Read(const std::string& a_path, ECS::World* a_pWorld)
	{
		Prefab _prefab;

		//----------------------------------------------------------------------------------
		// ワールドが引けないと中身を読めない(空のプレハブが返る)
		//
		// 返した空の実体はキャッシュに残るので、そのままだと
		//   ・実体化しても何も乗っていないエンティティが出る
		//   ・エディターのインスペクターにも空のまま出るので、保存するとアセットが消える
		// 黙って空を返すのがいちばん危ないため、必ず知らせる。
		//----------------------------------------------------------------------------------
		if (!a_pWorld || !a_pWorld->IsInit())
		{
			ENGINE_WARNING("[Prefab] ワールドが無いので読み込めませんでした : %s", a_path.c_str());
			return _prefab;
		}

		// 形式は起動設定任せ(Auto)。
		// JSON を読む設定なら .ojprfb があればそちらを読むので、コンポーネントに
		// フィールドを足しても保存済みのプレハブが壊れない。読まない設定(提出用)は .obprfb のみ
		ArchiveIO::Open(Persistence::Archive::EMode::Load, a_path, EXTENSION,
			[&](Persistence::Archive& a_ar) { _prefab.Archive(a_ar, a_pWorld); });
		return _prefab;
	}

	void Write(const std::string& a_path, Prefab& a_prefab, ECS::World* a_pWorld)
	{
		//------------------------------------------------------------------------------
		// ワールドが無いと何も書けない
		//
		// コンポーネント名はワールドのメタ情報から引くので、ワールドが無いと
		// 名前が1つも出ず「コンポーネントを持たないプレハブ」を書き出してしまう。
		// 書き出し先は既存のアセットなので、それは中身の消去になる。
		//------------------------------------------------------------------------------
		if (!a_pWorld)
		{
			ENGINE_WARNING("[Prefab] ワールドが無いので保存しません(中身が消えるため) : %s", a_path.c_str());
			return;
		}

		CreateDirectoryOf(a_path);
		ArchiveIO::Open(Persistence::Archive::EMode::Save, a_path, EXTENSION,
			[&](Persistence::Archive& a_ar) { a_prefab.Archive(a_ar, a_pWorld); });
	}

	void Create(AssetDatabase& a_assetDB, ECS::World* a_pWorld, const std::string& a_path, const std::string& a_name)
	{
		const std::string _basePath = std::string(ASSET_DIR) + a_path + "/" + a_name;

		// すでに存在するなら作らない
		if (a_assetDB.GetGUIDFromFilePath(_basePath) != Core::DEFAULT_GUID)
		{
			ENGINE_LOG("すでに作成されたプレハブです : %s", _basePath.c_str());
			return;
		}

		// 書き出すだけでよい。
		// メタファイルとGUIDは、AssetDatabase の監視が新しいファイルを見つけて用意する
		Prefab _prefab;
		Write(_basePath, _prefab, a_pWorld);
	}

	ECS::World* FindWorld(const ResourceBuildContext* a_pContext)
	{
		auto* _pSceneManager = a_pContext ? a_pContext->pSceneManager : nullptr;
		ECS::World* _pWorld = _pSceneManager ? _pSceneManager->RefWorld() : nullptr;
		return (_pWorld && _pWorld->IsInit()) ? _pWorld : nullptr;
	}

	void CreateDirectoryOf(const std::string& a_path)
	{
		const auto _dir = Core::File::GetDirFromPath(a_path);
		if (_dir.empty()) return;

		std::error_code _ec;
		std::filesystem::create_directories(_dir, _ec);
	}
}
