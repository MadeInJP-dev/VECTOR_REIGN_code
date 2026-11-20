#include "ObjectSerializer.h"

#include "Engine/GameObject/ObjectManager/ObjectManager.h"
#include "Engine/GameObject/ObjectMetaRegistry/ObjectMetaRegistry.h"

namespace Engine::GameObject
{
	void ObjectSerializer::Archive(Persistence::Archive& a_ar, ObjectManager& a_objectManager, const ObjectMetaRegistry& a_objMetaRegistry)
	{
		if (a_ar.IsSaving())
		{
			IssueMissingGUIDs(a_objectManager);

			// 親が子より前に来るように、根ごとに「根 → その子孫」の順で並べる。
			// 更新の並び(GetUpdateLayers)は使わない : 段の途中から保存が走っても、回している並びに触れないため
			const ObjectHierarchy& _hierarchy = a_objectManager.GetHierarchy();
			std::vector<ObjectHandle> _saveHandles = {};
			for (const ObjectHandle& _rootHandle : _hierarchy.GetRoots())
			{
				_saveHandles.push_back(_rootHandle);
				_hierarchy.CollectDescendants(_rootHandle, _saveHandles);
			}

			SaveRecords(a_ar, a_objectManager, a_objMetaRegistry, _saveHandles, {});
			return;
		}

		const std::vector<LoadedLink> _loadedLinks = LoadRecords(a_ar, a_objectManager, a_objMetaRegistry);

		// 全員を並べ終えたので親をつなぐ(親が配列で後ろに居ることがあるため)
		ConnectLoadedParents(a_objectManager, _loadedLinks, {});

		// 置き場所をワールドの値で持っていた古いシーンを、親から見た値へ直す
		RebaseLegacyObjects(a_objectManager, _loadedLinks);

		// 全員がそろったので、その場で初期化を通す(Start では FindByGUID で互いを引ける)
		a_objectManager.RunInitPhases();
	}

	//======================================================================================
	// プレハブ : 部分木の保存
	//--------------------------------------------------------------------------------------
	// シーンと同じ1体ぶんの並び(GameObjects の配列)で書く。
	// 根の親は書かない(置くときに、置いた先の親へつなぐため)
	//======================================================================================
	void ObjectSerializer::SavePrefab(Persistence::Archive& a_ar, ObjectManager& a_objectManager, const ObjectMetaRegistry& a_objMetaRegistry, ObjectHandle a_rootHandle)
	{
		if (!a_objectManager.IsAlive(a_rootHandle) || !a_ar.IsSaving()) return;

		IssueMissingGUIDs(a_objectManager);

		std::vector<ObjectHandle> _subtreeHandles = { a_rootHandle };
		a_objectManager.GetHierarchy().CollectDescendants(a_rootHandle, _subtreeHandles);

		SaveRecords(a_ar, a_objectManager, a_objMetaRegistry, _subtreeHandles, a_rootHandle);
	}

	//======================================================================================
	// プレハブ : 置く
	//--------------------------------------------------------------------------------------
	// 中に居る全員の GUID を新しいものへ置き換えてから読み込む。
	// 文字列のまま置き換えるので、中どうしの参照(親・項目移動の前と次・進行役が指す相手)も
	// 一緒に新しい GUID へ付け替わる。中に居ない相手への参照はそのまま残る。
	// 置いたあとは元のアセットとつながらない(写すだけ)
	//======================================================================================
	ObjectHandle ObjectSerializer::InstantiatePrefab(const nlohmann::json& a_prefabJson, ObjectManager& a_objectManager, const ObjectMetaRegistry& a_objMetaRegistry, ObjectHandle a_parentHandle)
	{
		const auto _itObjects = a_prefabJson.find("GameObjects");
		if (_itObjects == a_prefabJson.end() || !_itObjects->is_array()) return {};

		std::string _text = a_prefabJson.dump();
		for (const nlohmann::json& _record : *_itObjects)
		{
			const auto _itGUID = _record.find("GUID");
			if (_itGUID == _record.end() || !_itGUID->is_string()) continue;

			const std::string _oldGUID = _itGUID->get<std::string>();
			Core::GUID _newGUID = {};
			_newGUID.Create();
			const std::string _newText = _newGUID.String();

			for (size_t _pos = _text.find(_oldGUID); _pos != std::string::npos; _pos = _text.find(_oldGUID, _pos + _newText.size()))
			{
				_text.replace(_pos, _oldGUID.size(), _newText);
			}
		}

		nlohmann::json _json = nlohmann::json::parse(_text);
		Persistence::Archive _ar(Persistence::Archive::EMode::Load, _json);

		const std::vector<LoadedLink> _loadedLinks = LoadRecords(_ar, a_objectManager, a_objMetaRegistry);
		ConnectLoadedParents(a_objectManager, _loadedLinks, a_parentHandle);

		a_objectManager.RunInitPhases();

		// 根 = 親を持たずに書かれていたもの(SavePrefab が先頭に書く)
		for (const LoadedLink& _link : _loadedLinks)
		{
			if (!_link.parentGUID.IsValid()) return _link.handle;
		}
		return _loadedLinks.empty() ? ObjectHandle{} : _loadedLinks.front().handle;
	}

	//======================================================================================
	// 保存
	//======================================================================================
	void ObjectSerializer::IssueMissingGUIDs(ObjectManager& a_objectManager)
	{
		// 親の GUID を書くので、先に全員へ GUID を行き渡らせておく。
		// 1体ずつ発行していると、配列で子より後ろに居る親がまだ GUID を持っておらず、
		// 子が空の親を書いてしまう
		std::vector<std::optional<std::unique_ptr<BaseObject>>>& _objects = a_objectManager.m_upObjectPool.RefAll();
		for (std::optional<std::unique_ptr<BaseObject>>& _opObject : _objects)
		{
			if (!_opObject.has_value() || !_opObject.value()) continue;

			BaseObject& _object = *_opObject.value();
			if (_object.GetGUID().IsValid()) continue;

			Core::GUID _guid = {};
			_guid.Create();
			_object.SetGUID(_guid);
			a_objectManager.m_guidMap[_guid] = _object.GetHandle();
		}
	}

	void ObjectSerializer::SaveRecords(
		Persistence::Archive& a_ar,
		ObjectManager& a_objectManager,
		const ObjectMetaRegistry& a_objMetaRegistry,
		const std::vector<ObjectHandle>& a_handles,
		ObjectHandle a_rootWithoutParentHandle)
	{
		ObjectContext& _context = a_objectManager.RefObjectContext();

		size_t _count = a_handles.size();
		if (!a_ar.BeginArray("GameObjects", _count)) return;

		for (size_t _i = 0; _i < _count; ++_i)
		{
			if (!a_ar.BeginObject(_i)) continue;

			const ObjectHandle _handle = a_handles[_i];
			BaseObject* _pObject = a_objectManager.RefObject(_handle);
			if (_pObject)
			{
				// C++ の型から登録済みのタイプIDを引く(未登録なら読み込みで復元できないので知らせる)
				uint32_t _typeID = a_objMetaRegistry.GetTypeID(_pObject->GetTypeChain()->key);
				if (_typeID == INVALID_OBJECT_TYPE_ID)
				{
					ENGINE_WARNING("[ObjectSerializer] 未登録のクラスを保存しようとしました : %s", std::string(_pObject->GetTypeChain()->name).c_str());
				}

				Core::GUID _guid = _pObject->GetGUID();

				// 親はハンドルを保存できないので GUID に直して書く(プレハブの根は書かない)
				const bool _isWriteParent = (_handle != a_rootWithoutParentHandle);
				const BaseObject* _pParent = _isWriteParent ? a_objectManager.GetBaseObject(a_objectManager.GetParent(_handle)) : nullptr;
				Core::GUID _parentGUID = _pParent ? _pParent->GetGUID() : Core::GUID{};

				a_ar.Field("TypeIndex", _typeID);
				a_ar.GUIDField("GUID", _guid);
				a_ar.GUIDField("ParentGUID", _parentGUID);

				// 個別データ
				if (a_ar.BeginGroup("Data"))
				{
					{
						Persistence::ArchiveSection _section(a_ar, "ObjectData");
						_pObject->Archive(a_ar, _context);
					}
					a_ar.EndGroup();
				}

				// 基底のぶん(名前など)。置き場所はいつも親から見た値で書く
				std::string _name = _pObject->GetName();
				bool _isLocalSpace = true;
				ArchiveBase(a_ar, _name, _isLocalSpace);
			}

			a_ar.EndObject();
		}
		a_ar.EndArray();
	}

	//======================================================================================
	// 読み込み
	//======================================================================================
	std::vector<ObjectSerializer::LoadedLink> ObjectSerializer::LoadRecords(Persistence::Archive& a_ar, ObjectManager& a_objectManager, const ObjectMetaRegistry& a_objMetaRegistry)
	{
		ObjectContext& _context = a_objectManager.RefObjectContext();

		std::vector<LoadedLink> _loadedLinks = {};

		size_t _count = 0;
		if (!a_ar.BeginArray("GameObjects", _count)) return _loadedLinks;

		for (size_t _i = 0; _i < _count; ++_i)
		{
			if (!a_ar.BeginObject(_i)) continue;

			uint32_t _savedTypeID = INVALID_OBJECT_TYPE_ID;
			Core::GUID _guid = {};
			Core::GUID _parentGUID = {};
			a_ar.Field("TypeIndex", _savedTypeID);
			a_ar.GUIDField("GUID", _guid);
			a_ar.GUIDField("ParentGUID", _parentGUID);

			// ファクトリで実体を作る(旧名で保存されたものは MigrateName の既定値が入る)
			std::unique_ptr<BaseObject> _upObject = a_objMetaRegistry.CreateFromSaved(_savedTypeID);
			BaseObject* _pObject = _upObject.get();
			if (!_upObject)
			{
				ENGINE_WARNING("[ObjectSerializer] タイプIDからクラスを復元できませんでした : %u", _savedTypeID);
			}

			// 保存データの復元(復元できなかったクラスのぶんは区切りで読み飛ばす)
			if (a_ar.BeginGroup("Data"))
			{
				{
					Persistence::ArchiveSection _section(a_ar, "ObjectData");
					if (_pObject) _pObject->Archive(a_ar, _context);
				}
				a_ar.EndGroup();
			}

			// 基底のぶん。持たない古いシーンでは空の名前・ワールドの置き場所のまま
			std::string _name = {};
			bool _isLocalSpace = false;
			ArchiveBase(a_ar, _name, _isLocalSpace);

			if (_upObject)
			{
				_upObject->SetGUID(_guid);
				_upObject->SetName(_name);

				// いったん根で登録し、親は全員を読み終えてからつなぐ
				const ObjectHandle _handle = a_objectManager.Register(std::move(_upObject), {});
				_loadedLinks.push_back({ _handle, _parentGUID, _isLocalSpace });
			}

			a_ar.EndObject();
		}
		a_ar.EndArray();

		return _loadedLinks;
	}

	void ObjectSerializer::ConnectLoadedParents(ObjectManager& a_objectManager, const std::vector<LoadedLink>& a_loadedLinks, ObjectHandle a_rootParentHandle)
	{
		for (const LoadedLink& _link : a_loadedLinks)
		{
			ObjectHandle _parentHandle = a_rootParentHandle;

			if (_link.parentGUID.IsValid())
			{
				_parentHandle = a_objectManager.FindHandleByGUID(_link.parentGUID);
				if (!_parentHandle.IsValid())
				{
					ENGINE_WARNING("[ObjectSerializer] 親が見つからないので根に置きます : 親 %s", _link.parentGUID.String().c_str());
					_parentHandle = a_rootParentHandle;
				}
			}

			if (!_parentHandle.IsValid()) continue;

			// 保存した値は親から見たローカルなので、置き場所は直さない
			if (!a_objectManager.SetParent(_link.handle, _parentHandle, false))
			{
				ENGINE_WARNING("[ObjectSerializer] 親子が輪になるので根に置きます : 親 %s", _link.parentGUID.String().c_str());
			}
		}
	}

	//======================================================================================
	// 古いシーンの置き場所を、親から見た値へ直す
	//--------------------------------------------------------------------------------------
	// 親子が座標を伝える前に保存されたもの(IsLocalSpace を持たない)は、置き場所がワールドの値で入っている。
	// 根から順に下りるので、子を直すときには親がもう直してあり、親の CalcWorldMatrix がこれからの値になる。
	// 古い値はワールドそのものなので、「これまでの親」は単位行列として渡す。
	// 直したものは次の保存からローカルで書かれるので、通るのは一度だけ
	//======================================================================================
	void ObjectSerializer::RebaseLegacyObjects(ObjectManager& a_objectManager, const std::vector<LoadedLink>& a_loadedLinks)
	{
		std::unordered_set<ObjectHandle> _legacySet = {};
		for (const LoadedLink& _link : a_loadedLinks)
		{
			if (!_link.isLocalSpace) _legacySet.insert(_link.handle);
		}
		if (_legacySet.empty()) return;

		for (const ObjectHandle& _rootHandle : a_objectManager.GetHierarchy().GetRoots())
		{
			RebaseLegacyDescendants(a_objectManager, _rootHandle, _legacySet);
		}
	}

	void ObjectSerializer::RebaseLegacyDescendants(ObjectManager& a_objectManager, ObjectHandle a_handle, const std::unordered_set<ObjectHandle>& a_legacySet)
	{
		const BaseObject* _pObject = a_objectManager.GetBaseObject(a_handle);
		if (!_pObject) return;

		const Math::Matrix _parentWorld = _pObject->CalcWorldMatrix();

		for (const ObjectHandle& _childHandle : a_objectManager.GetChildren(a_handle))
		{
			BaseObject* _pChild = a_objectManager.RefObject(_childHandle);
			if (!_pChild) continue;

			if (a_legacySet.contains(_childHandle)) _pChild->RebaseLocal(Math::Matrix::Identity(), _parentWorld);

			RebaseLegacyDescendants(a_objectManager, _childHandle, a_legacySet);
		}
	}

	//======================================================================================
	// 基底の値
	//--------------------------------------------------------------------------------------
	// 後から足したので、1体ぶんの個別データ(Data)の後ろへ区切りで囲んで置く。
	// 区切りを持たない古い .ob* では IsLegacyLayout が立ち、何も読まずに既定値のまま残る
	//======================================================================================
	void ObjectSerializer::ArchiveBase(Persistence::Archive& a_ar, std::string& a_name, bool& a_isLocalSpace)
	{
		if (!a_ar.BeginGroup("Base")) return;
		{
			Persistence::ArchiveSection _section(a_ar, "BaseObject");
			if (!a_ar.IsLegacyLayout())
			{
				a_ar.StringField("Name", a_name);

				// 置き場所を親から見た値で書いたか。これを持たないシーンはワールドの値で入っている
				a_ar.Field("IsLocalSpace", a_isLocalSpace);
			}
		}
		a_ar.EndGroup();
	}
}
