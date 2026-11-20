#include "ObjectManager.h"

#include "Engine/ECS/World/World.h"
#include "Engine/GameObject/ObjectMetaRegistry/ObjectMetaRegistry.h"
#include "Engine/GameObject/ObjectSerializer/ObjectSerializer.h"

namespace Engine::GameObject
{
	ObjectManager::ObjectManager(Engine::ECS::World* a_pWorld)
	{
		// 各オブジェクトへ配る束 : サービス群はワールドが持っているものをそのまま使う
		m_objContext.pWorld = a_pWorld;
		m_objContext.pServices = a_pWorld ? a_pWorld->RefEngineServices() : nullptr;

		// TODO : ObjectContext::pObjectManager は GameObjectManager を指す型なので、まだ載せられない。
		//        GameObjectManager から置き換えるときに、型をこのクラスへ変える
		m_objContext.pObjectManager = nullptr;

		m_upHierarchy = std::make_unique<ObjectHierarchy>();
	}

	ObjectManager::~ObjectManager()
	{
		// 借りているもの(サウンドインスタンス等)を返してから破棄する
		for (std::optional<std::unique_ptr<BaseObject>>& _opObject : m_upObjectPool.RefAll())
		{
			if (!_opObject.has_value() || !_opObject.value()) continue;
			_opObject.value()->Release(m_objContext);
		}

		m_upHierarchy->Clear();
		m_upObjectPool.Release();
	}

	//======================================================================================
	// フレームの処理
	//======================================================================================
	void ObjectManager::BeginFrame(float a_dt)
	{
		m_objContext.dt = a_dt;

		// 消すものを先に外す : 足してすぐ消されたものへは初期化を通さない
		IsExpiredCheck();

		// 足されたものの初期化を通す
		RunInitPhases();

		// フレームの番号を進める(1フレームだけ有効な集計を持つ側が見る)
		++m_objContext.frameIndex;
	}

	void ObjectManager::PreUpdate(float a_dt)	{ ExecutePhase(EUpdatePhase::PreUpdate, a_dt); }
	void ObjectManager::Update(float a_dt)		{ ExecutePhase(EUpdatePhase::Update, a_dt); }
	void ObjectManager::PostUpdate(float a_dt)	{ ExecutePhase(EUpdatePhase::PostUpdate, a_dt); }
	void ObjectManager::PreDraw(float a_dt)		{ ExecutePhase(EUpdatePhase::PreDraw, a_dt); }
	void ObjectManager::Draw(float a_dt)		{ ExecutePhase(EUpdatePhase::Draw, a_dt); }
	void ObjectManager::PostDraw(float a_dt)	{ ExecutePhase(EUpdatePhase::PostDraw, a_dt); }

	void ObjectManager::ExecutePhase(EUpdatePhase a_phase, float a_dt)
	{
		m_objContext.dt = a_dt;

		// 並びは段の頭でだけ作り直す(回している途中では作り直さない)
		m_upHierarchy->RefreshUpdateLayers();

		for (const std::vector<ObjectHandle>& _layer : m_upHierarchy->GetUpdateLayers())
		{
			for (const ObjectHandle& _handle : _layer)
			{
				// 段の途中で消されたもの(プールから外れた)は世代で弾かれる
				BaseObject* _pObject = RefObject(_handle);
				if (!_pObject) continue;

				// 初期化を通し終えていないもの・消える札の立ったものは回さない
				if (_pObject->GetInitPhase() != EObjectInitPhase::Active) continue;
				if (_pObject->IsExpired()) continue;

				ExecuteObject(*_pObject, a_phase, m_objContext);
			}
		}
	}

	void ObjectManager::ExecuteObject(BaseObject& a_object, EUpdatePhase a_phase, ObjectContext& a_context)
	{
		switch (a_phase)
		{
		case EUpdatePhase::PreUpdate:
			a_object.PreUpdate(a_context);
			break;
		case EUpdatePhase::Update:
			a_object.Update(a_context);
			break;
		case EUpdatePhase::PostUpdate:
			// TODO : BaseObject に PostUpdate を足したら呼ぶ
			break;
		case EUpdatePhase::PreDraw:
			// TODO : BaseObject に PreDraw を足したら呼ぶ
			break;
		case EUpdatePhase::Draw:
			a_object.Draw(a_context);
			break;
		case EUpdatePhase::PostDraw:
			// TODO : BaseObject に PostDraw を足したら呼ぶ
			break;
		default:
			break;
		}
	}

	//======================================================================================
	// 追加
	//======================================================================================
	ObjectHandle ObjectManager::AddObjectByTypeID(uint32_t a_typeID, ObjectHandle a_parentHandle)
	{
		const ObjectMetaRegistry* _pRegistry = m_objContext.pServices ? m_objContext.pServices->pObjectRegistry : nullptr;
		if (!_pRegistry) return {};

		std::unique_ptr<BaseObject> _upObject = _pRegistry->Create(a_typeID);
		if (!_upObject) return {};

		// 新規GUIDを発行
		Core::GUID _guid = {};
		_guid.Create();
		_upObject->SetGUID(_guid);

		return Register(std::move(_upObject), a_parentHandle);
	}

	ObjectHandle ObjectManager::Register(std::unique_ptr<BaseObject> a_upObject, ObjectHandle a_parentHandle)
	{
		if (!a_upObject) return {};

		const Core::GUID _guid = a_upObject->GetGUID();

		[[maybe_unused]] BaseObject* _pObject = a_upObject.get();
		const ObjectHandle _handle = m_upObjectPool.Add(std::move(a_upObject));

		// TODO : BaseObject::m_handle へ入れる口(ObjectManager を friend にした SetHandle など)ができたら、
		//        ここで _pObject->SetHandle(_handle) のように刻む

		// GUID が有効なら対応表へ
		if (_guid.IsValid()) m_guidMap[_guid] = _handle;

		// 親子へ登録(親が居なければ根)
		m_upHierarchy->Register(_handle, a_parentHandle);

		// 初期化は次の BeginFrame(読み込みならその場)で通す
		m_pendingInitHandles.push_back(_handle);

		return _handle;
	}

	//======================================================================================
	// 参照
	//======================================================================================
	BaseObject* ObjectManager::RefObject(ObjectHandle a_handle)
	{
		std::unique_ptr<BaseObject>* _pupObject = m_upObjectPool.Ref(a_handle);
		return _pupObject ? _pupObject->get() : nullptr;
	}

	const BaseObject* ObjectManager::GetBaseObject(ObjectHandle a_handle) const
	{
		const std::unique_ptr<BaseObject>* _pupObject = m_upObjectPool.Get(a_handle);
		return _pupObject ? _pupObject->get() : nullptr;
	}

	ObjectHandle ObjectManager::FindByGUID(const Core::GUID& a_guid) const
	{
		auto _it = m_guidMap.find(a_guid);
		return (_it != m_guidMap.end()) ? _it->second : ObjectHandle{};
	}

	//======================================================================================
	// 親子
	//======================================================================================
	bool ObjectManager::SetParent(ObjectHandle a_childHandle, ObjectHandle a_parentHandle)
	{
		if (!IsAlive(a_childHandle)) return false;
		if (a_parentHandle.IsValid() && !IsAlive(a_parentHandle)) return false;

		// TODO : 行列の追従(CalcWorldMatrix / RebaseLocal)は、まだ BaseObject が持つ親のポインタで動いている。
		//        親子をこちらへ移すときに、見た目の置き場所を保つ付け替え(RebaseLocal)もここで行う
		return m_upHierarchy->ConnectParent(a_childHandle, a_parentHandle);
	}

	//======================================================================================
	// 消去
	//--------------------------------------------------------------------------------------
	// 親が消えるなら子も一緒に消す(子だけ残すと、親に追従していた置き場所が急に変わるため)。
	// 子から先に消すので、Release の中で親はまだ引ける
	//======================================================================================
	void ObjectManager::IsExpiredCheck()
	{
		// 消える札の立ったものを集める
		std::vector<ObjectHandle> _expiredHandles = {};

		std::vector<std::optional<std::unique_ptr<BaseObject>>>& _objects = m_upObjectPool.RefAll();
		for (size_t _idx = 0; _idx < _objects.size(); ++_idx)
		{
			std::optional<std::unique_ptr<BaseObject>>& _opObject = _objects[_idx];
			if (!_opObject.has_value() || !_opObject.value()) continue;
			if (!_opObject.value()->IsExpired()) continue;

			const uint16_t _index = static_cast<uint16_t>(_idx);
			_expiredHandles.emplace_back(_index, m_upObjectPool.GetGeneration(_index));
		}

		if (_expiredHandles.empty()) return;

		// 子孫も消す側へ足す(親 → 子の順に並ぶ)
		std::vector<ObjectHandle> _destroyHandles = {};
		std::unordered_set<ObjectHandle> _destroySet = {};
		for (const ObjectHandle& _handle : _expiredHandles)
		{
			std::vector<ObjectHandle> _subtree = { _handle };
			m_upHierarchy->CollectDescendants(_handle, _subtree);

			for (const ObjectHandle& _subHandle : _subtree)
			{
				if (_destroySet.insert(_subHandle).second) _destroyHandles.push_back(_subHandle);
			}
		}

		// 子から先に消す
		for (auto _it = _destroyHandles.rbegin(); _it != _destroyHandles.rend(); ++_it)
		{
			const ObjectHandle _handle = *_it;

			BaseObject* _pObject = RefObject(_handle);
			if (!_pObject) continue;

			// 解放処理を走らせる
			_pObject->Release(m_objContext);

			// 親子・GUID の対応表から外す
			m_upHierarchy->Unregister(_handle);
			m_guidMap.erase(_pObject->GetGUID());

			// プールから削除(ここで実体が壊れる)
			m_upObjectPool.Remove(_handle);
		}

		// 初期化待ちのうち消えたものは外す
		std::erase_if(m_pendingInitHandles, [this](const ObjectHandle& a_handle) { return !IsAlive(a_handle); });
	}

	//======================================================================================
	// 初期化フェーズ
	//======================================================================================
	void ObjectManager::RunInitPhases()
	{
		// 初期化の中で足されたものは待ちに積まれるので、空になるまで周を重ねる
		while (!m_pendingInitHandles.empty())
		{
			const std::vector<ObjectHandle> _handles = std::move(m_pendingInitHandles);
			m_pendingInitHandles.clear();

			// 1フェーズごとに全員を回す
			for (const EObjectInitPhase _phase : { EObjectInitPhase::PostDeserialize, EObjectInitPhase::Awake, EObjectInitPhase::Start })
			{
				for (const ObjectHandle& _handle : _handles)
				{
					BaseObject* _pObject = RefObject(_handle);
					if (!_pObject || _pObject->GetInitPhase() != _phase) continue;

					switch (_phase)
					{
					case EObjectInitPhase::PostDeserialize:
						_pObject->PostDeserialize(m_objContext);
						_pObject->SetInitPhase(EObjectInitPhase::Awake);
						break;
					case EObjectInitPhase::Awake:
						_pObject->Awake(m_objContext);
						_pObject->SetInitPhase(EObjectInitPhase::Start);
						break;
					case EObjectInitPhase::Start:
						_pObject->Start(m_objContext);
						_pObject->SetInitPhase(EObjectInitPhase::Active);
						break;
					default:
						break;
					}
				}
			}
		}
	}

	//======================================================================================
	// シリアライズ・デシリアライズ
	//======================================================================================
	void ObjectManager::Archive(Persistence::Archive& a_ar, const ObjectMetaRegistry* a_pObjMetaRegistry)
	{
		if (!a_pObjMetaRegistry)
		{
			ENGINE_WARNING("[ObjectManager] ObjectMetaRegistry が無いため保存・読み込みできません");
			return;
		}

		ObjectSerializer::Archive(a_ar, *this, *a_pObjMetaRegistry);
	}
}
