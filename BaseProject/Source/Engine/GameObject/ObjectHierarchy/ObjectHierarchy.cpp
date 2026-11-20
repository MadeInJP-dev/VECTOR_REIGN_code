#include "ObjectHierarchy.h"

#include "../BaseObject/BaseObject.h"

namespace Engine::GameObject
{
	//======================================================================================
	// 登録・解除
	//======================================================================================
	void ObjectHierarchy::Register(ObjectHandle a_selfHandle, ObjectHandle a_parentHandle)
	{
		// ハンドル有効チェック
		if (!a_selfHandle.IsValid()) return;

		// 登録済みなら付け替えだけにする
		if (IsRegistered(a_selfHandle))
		{
			ConnectParent(a_selfHandle, a_parentHandle);
			return;
		}

		Node& _node = m_hierarchyNodeMap[a_selfHandle];

		// 親が未登録なら根に置く(読み込みで親が後ろに居るときは、全員を登録してから ConnectParent で付け直す)
		const ObjectHandle _parentHandle = IsRegistered(a_parentHandle) ? a_parentHandle : ObjectHandle{};
		AttachToParent(a_selfHandle, _node, _parentHandle);
	}

	void ObjectHierarchy::Unregister(ObjectHandle a_selfHandle)
	{
		Node* _pNode = RefNode(a_selfHandle);
		if (!_pNode) return;

		DetachFromParent(a_selfHandle, *_pNode);

		// 残った子は根になる(一緒に消すなら、呼ぶ側が先に消している)
		for (const ObjectHandle& _childHandle : _pNode->childHandles)
		{
			Node* _pChildNode = RefNode(_childHandle);
			if (!_pChildNode) continue;

			_pChildNode->parentHandle = {};
			m_rootHandles.push_back(_childHandle);
		}

		m_hierarchyNodeMap.erase(a_selfHandle);
		m_isLayerDirty = true;
	}

	void ObjectHierarchy::Clear()
	{
		m_hierarchyNodeMap.clear();
		m_rootHandles.clear();
		m_updateLayers.clear();
		m_isLayerDirty = false;
	}

	//======================================================================================
	// 親子
	//======================================================================================
	bool ObjectHierarchy::ConnectParent(ObjectHandle a_selfHandle, ObjectHandle a_parentHandle)
	{
		Node* _pNode = RefNode(a_selfHandle);
		if (!_pNode) return false;

		// 親が変わらないなら何もしない
		if (_pNode->parentHandle == a_parentHandle) return true;

		// 親に指定されたものが登録されていない
		if (a_parentHandle.IsValid() && !IsRegistered(a_parentHandle)) return false;

		// 自分自身・自分の子孫を親にすると輪ができて、根から辿る処理が終わらなくなる
		if (a_parentHandle == a_selfHandle) return false;
		if (a_parentHandle.IsValid() && IsDescendantOf(a_parentHandle, a_selfHandle)) return false;

		DetachFromParent(a_selfHandle, *_pNode);
		AttachToParent(a_selfHandle, *_pNode, a_parentHandle);
		return true;
	}

	ObjectHandle ObjectHierarchy::GetParent(ObjectHandle a_selfHandle) const
	{
		const Node* _pNode = GetNode(a_selfHandle);
		return _pNode ? _pNode->parentHandle : ObjectHandle{};
	}

	const std::vector<ObjectHandle>& ObjectHierarchy::GetChildren(ObjectHandle a_selfHandle) const
	{
		const Node* _pNode = GetNode(a_selfHandle);
		if (_pNode) return _pNode->childHandles;

		// 未登録なら空(静的なので寿命は安全)
		static const std::vector<ObjectHandle> EMPTY = {};
		return EMPTY;
	}

	bool ObjectHierarchy::IsDescendantOf(ObjectHandle a_selfHandle, ObjectHandle a_ancestorHandle) const
	{
		if (!a_ancestorHandle.IsValid()) return false;

		// 輪は ConnectParent が作らせないので、根まで辿れば必ず止まる
		for (ObjectHandle _current = GetParent(a_selfHandle); _current.IsValid(); _current = GetParent(_current))
		{
			if (_current == a_ancestorHandle) return true;
		}
		return false;
	}

	void ObjectHierarchy::CollectDescendants(ObjectHandle a_selfHandle, std::vector<ObjectHandle>& a_outHandles) const
	{
		for (const ObjectHandle& _childHandle : GetChildren(a_selfHandle))
		{
			a_outHandles.push_back(_childHandle);
			CollectDescendants(_childHandle, a_outHandles);
		}
	}

	//======================================================================================
	// 更新
	//======================================================================================
	void ObjectHierarchy::ExecutePhase(ObjectPool& a_objectPool, EUpdatePhase a_phase, ObjectContext& a_context)
	{
		// 並びは段の頭でだけ作り直す。
		// 段の途中で足した・付け替えたものは札が立つだけで、回している並びは変わらない
		// (足したものは次の段から回る)
		RebuildUpdateLayersIfDirty();

		for (const std::vector<ObjectHandle>& _layer : m_updateLayers)
		{
			for (const ObjectHandle& _handle : _layer)
			{
				// 段の途中で消されたもの(プールから外れた)は世代で弾かれる
				std::unique_ptr<BaseObject>* _pupObject = a_objectPool.Ref(_handle);
				if (!_pupObject || !*_pupObject) continue;

				BaseObject& _object = **_pupObject;

				// 初期化を通し終えていないもの・消える札の立ったものは回さない
				if (_object.GetInitPhase() != EObjectInitPhase::Active) continue;
				if (_object.IsExpired()) continue;

				ExecuteObject(_object, a_phase, a_context);
			}
		}
	}

	const std::vector<std::vector<ObjectHandle>>& ObjectHierarchy::GetUpdateLayers()
	{
		RebuildUpdateLayersIfDirty();
		return m_updateLayers;
	}

	void ObjectHierarchy::ExecuteObject(BaseObject& a_object, EUpdatePhase a_phase, ObjectContext& a_context)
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
	// 内部
	//======================================================================================
	ObjectHierarchy::Node* ObjectHierarchy::RefNode(ObjectHandle a_handle)
	{
		auto _it = m_hierarchyNodeMap.find(a_handle);
		return (_it != m_hierarchyNodeMap.end()) ? &_it->second : nullptr;
	}

	const ObjectHierarchy::Node* ObjectHierarchy::GetNode(ObjectHandle a_handle) const
	{
		auto _it = m_hierarchyNodeMap.find(a_handle);
		return (_it != m_hierarchyNodeMap.end()) ? &_it->second : nullptr;
	}

	void ObjectHierarchy::DetachFromParent(ObjectHandle a_selfHandle, Node& a_node)
	{
		// 親が居れば親の子一覧、居なければルートの一覧から抜ける
		Node* _pParentNode = RefNode(a_node.parentHandle);
		std::vector<ObjectHandle>& _siblingHandles = _pParentNode ? _pParentNode->childHandles : m_rootHandles;
		std::erase(_siblingHandles, a_selfHandle);

		a_node.parentHandle = {};
		m_isLayerDirty = true;
	}

	void ObjectHierarchy::AttachToParent(ObjectHandle a_selfHandle, Node& a_node, ObjectHandle a_parentHandle)
	{
		Node* _pParentNode = RefNode(a_parentHandle);
		if (_pParentNode)
		{
			_pParentNode->childHandles.push_back(a_selfHandle);
			a_node.parentHandle = a_parentHandle;
		}
		else
		{
			m_rootHandles.push_back(a_selfHandle);
			a_node.parentHandle = {};
		}
		m_isLayerDirty = true;
	}

	void ObjectHierarchy::RebuildUpdateLayersIfDirty()
	{
		if (!m_isLayerDirty) return;
		m_isLayerDirty = false;

		m_updateLayers.clear();

		// 根から1段ずつ下りる。同じ段の中は、親の並び → 子の並び の順
		std::vector<ObjectHandle> _currentLayer = m_rootHandles;
		while (!_currentLayer.empty())
		{
			std::vector<ObjectHandle> _nextLayer = {};
			for (const ObjectHandle& _handle : _currentLayer)
			{
				const std::vector<ObjectHandle>& _childHandles = GetChildren(_handle);
				_nextLayer.insert(_nextLayer.end(), _childHandles.begin(), _childHandles.end());
			}

			m_updateLayers.push_back(std::move(_currentLayer));
			_currentLayer = std::move(_nextLayer);
		}
	}
}
