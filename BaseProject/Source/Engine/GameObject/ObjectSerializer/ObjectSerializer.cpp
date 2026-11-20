#include "ObjectSerializer.h"

#include "Engine/GameObject/ObjectManager/ObjectManager.h"
#include "Engine/GameObject/ObjectMetaRegistry/ObjectMetaRegistry.h"

namespace Engine::GameObject
{
	void ObjectSerializer::Archive(Persistence::Archive& a_ar, ObjectManager& a_objectManager, const ObjectMetaRegistry& a_objMetaRegistry)
	{
		if (a_ar.IsSaving())
		{
			SaveRecords(a_ar, a_objectManager, a_objMetaRegistry);
			return;
		}

		const std::vector<LoadedLink> _loadedLinks = LoadRecords(a_ar, a_objectManager, a_objMetaRegistry);

		// 全員を並べ終えたので親をつなぐ(親が配列で後ろに居ることがあるため)
		ConnectLoadedParents(a_objectManager, _loadedLinks);

		// TODO : 置き場所をワールドの値で持っていた古いシーン(IsLocalSpace が無いもの)の直しは、まだ入れていない

		// 全員がそろったので、その場で初期化を通す(Start では FindByGUID で互いを引ける)
		a_objectManager.RunInitPhases();
	}

	//======================================================================================
	// 保存
	//======================================================================================
	void ObjectSerializer::SaveRecords(Persistence::Archive& a_ar, ObjectManager& a_objectManager, const ObjectMetaRegistry& a_objMetaRegistry)
	{
		const ObjectHierarchy& _hierarchy = a_objectManager.GetHierarchy();
		ObjectContext& _context = a_objectManager.RefObjectContext();

		// 親が子より前に来るように、根ごとに「根 → その子孫」の順で並べる。
		// 更新の並び(GetUpdateLayers)は使わない : 段の途中から保存が走っても、回している並びに触れないため
		std::vector<ObjectHandle> _saveHandles = {};
		for (const ObjectHandle& _rootHandle : _hierarchy.GetRoots())
		{
			_saveHandles.push_back(_rootHandle);
			_hierarchy.CollectDescendants(_rootHandle, _saveHandles);
		}

		size_t _count = _saveHandles.size();
		if (!a_ar.BeginArray("GameObjects", _count)) return;

		for (size_t _i = 0; _i < _count; ++_i)
		{
			if (!a_ar.BeginObject(_i)) continue;

			BaseObject* _pObject = a_objectManager.RefObject(_saveHandles[_i]);
			if (_pObject)
			{
				// C++ の型から登録済みのタイプIDを引く(未登録なら読み込みで復元できないので知らせる)
				uint32_t _typeID = a_objMetaRegistry.GetTypeID(_pObject->GetTypeChain()->key);
				if (_typeID == INVALID_OBJECT_TYPE_ID)
				{
					ENGINE_WARNING("[ObjectSerializer] 未登録のクラスを保存しようとしました : %s", std::string(_pObject->GetTypeChain()->name).c_str());
				}

				Core::GUID _guid = _pObject->GetGUID();

				// 親はハンドルを保存できないので GUID に直して書く
				const BaseObject* _pParent = a_objectManager.GetBaseObject(_hierarchy.GetParent(_saveHandles[_i]));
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

				// 基底のぶん(名前など)
				std::string _name = _pObject->GetName();
				ArchiveBase(a_ar, _name);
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

			std::string _name = {};
			ArchiveBase(a_ar, _name);

			if (_upObject)
			{
				_upObject->SetGUID(_guid);
				_upObject->SetName(_name);

				// いったん根で登録し、親は全員を読み終えてからつなぐ
				const ObjectHandle _handle = a_objectManager.Register(std::move(_upObject), {});
				_loadedLinks.push_back({ _handle, _parentGUID });
			}

			a_ar.EndObject();
		}
		a_ar.EndArray();

		return _loadedLinks;
	}

	void ObjectSerializer::ConnectLoadedParents(ObjectManager& a_objectManager, const std::vector<LoadedLink>& a_loadedLinks)
	{
		for (const LoadedLink& _link : a_loadedLinks)
		{
			if (!_link.parentGUID.IsValid()) continue;

			const ObjectHandle _parentHandle = a_objectManager.FindByGUID(_link.parentGUID);
			if (!_parentHandle.IsValid())
			{
				ENGINE_WARNING("[ObjectSerializer] 親が見つからないので根に置きます : 親 %s", _link.parentGUID.String().c_str());
				continue;
			}

			// 親も子も居るので、失敗するのは輪になるときだけ
			if (!a_objectManager.SetParent(_link.handle, _parentHandle))
			{
				ENGINE_WARNING("[ObjectSerializer] 親子が輪になるので根に置きます : 親 %s", _link.parentGUID.String().c_str());
			}
		}
	}

	//======================================================================================
	// 基底の値
	//======================================================================================
	void ObjectSerializer::ArchiveBase(Persistence::Archive& a_ar, std::string& a_name)
	{
		if (!a_ar.BeginGroup("Base")) return;
		{
			Persistence::ArchiveSection _section(a_ar, "BaseObject");
			if (!a_ar.IsLegacyLayout())
			{
				a_ar.StringField("Name", a_name);

				// 置き場所を親から見た値で書いているか(GameObjectManager と同じ形にそろえる)
				bool _isLocalSpace = true;
				a_ar.Field("IsLocalSpace", _isLocalSpace);
			}
		}
		a_ar.EndGroup();
	}
}
