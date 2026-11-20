#pragma once

#include "Engine/GameObject/ObjectHierarchy/ObjectHierarchy.h"

namespace Engine::Persistence
{
	class Archive;
}

namespace Engine::GameObject
{
	class ObjectManager;
	class ObjectMetaRegistry;

	/// <summary>
	/// ObjectManager が持つオブジェクト全員の保存・読み込みを担当
	/// </summary>
	/// <remarks>
	/// 状態は持たず、渡された ObjectManager を読み書きするだけ(ObjectManager の friend)。
	/// 1体ぶんの形は GameObjectManager と同じ(TypeIndex / GUID / ParentGUID / Data / Base)。
	///
	/// 保存 : 親が子より前に来るように、根ごとに「根 → その子孫」の順で書く
	/// 読み込み : 全員を根として並べ終えてから親をつなぎ、その場で初期化を通す
	///
	/// TODO : プレハブの保存・配置(GameObjectManager::SavePrefab / InstantiatePrefab)もここへ移す
	/// </remarks>
	class ObjectSerializer
	{
	public:

		ObjectSerializer() = delete;

		/// <summary>
		/// 管理しているオブジェクトを全員保存する / 読み込んで足す
		/// </summary>
		/// <param name="a_ar">書き込み先・読み込み元</param>
		/// <param name="a_objectManager">保存する・読み込んだものを足す先</param>
		/// <param name="a_objMetaRegistry">型とタイプIDの対応表</param>
		static void Archive(Persistence::Archive& a_ar, ObjectManager& a_objectManager, const ObjectMetaRegistry& a_objMetaRegistry);

	private:

		// 読み込んだ1体ぶんの、つなぐ前の親の情報(親は全員を読み終えてからつなぐ)
		struct LoadedLink
		{
			ObjectHandle handle = {};
			Core::GUID parentGUID = {};
		};

		// 全員を書く
		static void SaveRecords(Persistence::Archive& a_ar, ObjectManager& a_objectManager, const ObjectMetaRegistry& a_objMetaRegistry);

		// 全員を読んで根として足し、つなぐ前の親の情報を返す
		static std::vector<LoadedLink> LoadRecords(Persistence::Archive& a_ar, ObjectManager& a_objectManager, const ObjectMetaRegistry& a_objMetaRegistry);

		// 読み込んだものの親を GUID からつなぐ
		static void ConnectLoadedParents(ObjectManager& a_objectManager, const std::vector<LoadedLink>& a_loadedLinks);

		// 1体ぶんの基底の値(名前など)
		static void ArchiveBase(Persistence::Archive& a_ar, std::string& a_name);
	};
}
