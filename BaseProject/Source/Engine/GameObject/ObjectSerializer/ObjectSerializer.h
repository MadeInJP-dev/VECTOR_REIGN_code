#pragma once

#include "Engine/GameObject/ObjectHierarchy/ObjectHierarchy.h"

#include <nlohmannJSON/json.hpp>	// プレハブの中身を受け取る

namespace Engine::Persistence
{
	class Archive;
}

namespace Engine::GameObject
{
	class ObjectManager;
	class ObjectMetaRegistry;

	/// <summary>
	/// ObjectManager が持つオブジェクトの保存・読み込み(シーンとプレハブ)を担当
	/// </summary>
	/// <remarks>
	/// 状態は持たず、渡された ObjectManager を読み書きするだけ(ObjectManager の friend)。
	/// 1体ぶんの形は TypeIndex / GUID / ParentGUID / Data / Base。
	///
	/// 保存 : 親が子より前に来るように、根ごとに「根 → その子孫」の順で書く
	/// 読み込み : 全員を根として並べ終えてから親をつなぎ、その場で初期化を通す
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

		/// <summary>
		/// a_rootHandle とその下を、シーンと同じ並びで書き出す(根の親は書かない : 置いた先の親へつなぐため)
		/// </summary>
		static void SavePrefab(Persistence::Archive& a_ar, ObjectManager& a_objectManager, const ObjectMetaRegistry& a_objMetaRegistry, ObjectHandle a_rootHandle);

		/// <summary>
		/// プレハブを置く : 中に居る全員の GUID を振り直してから読み込む
		/// </summary>
		/// <returns>置いた根(置けなければ無効なハンドル)</returns>
		static ObjectHandle InstantiatePrefab(const nlohmann::json& a_prefabJson, ObjectManager& a_objectManager, const ObjectMetaRegistry& a_objMetaRegistry, ObjectHandle a_parentHandle);

	private:

		// 読み込んだ1体ぶんの、つなぐ前の親の情報(親は全員を読み終えてからつなぐ)
		struct LoadedLink
		{
			ObjectHandle handle = {};
			Core::GUID parentGUID = {};
			bool isLocalSpace = false;	// 置き場所を親から見た値(ローカル)で保存してあるか
		};

		// GUID を持たないものへ発行する(親の GUID を書く前に全員へ行き渡らせる)
		static void IssueMissingGUIDs(ObjectManager& a_objectManager);

		// a_handles を GameObjects の配列として書く。a_rootWithoutParentHandle の親は書かない
		static void SaveRecords(
			Persistence::Archive& a_ar,
			ObjectManager& a_objectManager,
			const ObjectMetaRegistry& a_objMetaRegistry,
			const std::vector<ObjectHandle>& a_handles,
			ObjectHandle a_rootWithoutParentHandle);

		// 全員を読んで根として足し、つなぐ前の親の情報を返す(初期化は通さない)
		static std::vector<LoadedLink> LoadRecords(Persistence::Archive& a_ar, ObjectManager& a_objectManager, const ObjectMetaRegistry& a_objMetaRegistry);

		// 読み込んだものの親を GUID からつなぐ。親を持たずに書かれていたものは a_rootParentHandle へ付ける(無効なら根)
		static void ConnectLoadedParents(ObjectManager& a_objectManager, const std::vector<LoadedLink>& a_loadedLinks, ObjectHandle a_rootParentHandle);

		// 古いシーン(置き場所をワールドの値で持っていたもの)の子を、親から見た値へ直す
		static void RebaseLegacyObjects(ObjectManager& a_objectManager, const std::vector<LoadedLink>& a_loadedLinks);
		static void RebaseLegacyDescendants(ObjectManager& a_objectManager, ObjectHandle a_handle, const std::unordered_set<ObjectHandle>& a_legacySet);

		// 1体ぶんの基底の値(名前・置き場所をローカルで持っているか)。持たない古いシーンでは渡した値のまま返る
		static void ArchiveBase(Persistence::Archive& a_ar, std::string& a_name, bool& a_isLocalSpace);
	};
}
