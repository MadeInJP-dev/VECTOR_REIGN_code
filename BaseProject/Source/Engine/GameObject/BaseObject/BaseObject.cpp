#include "BaseObject.h"

#include "../ObjectManager/ObjectManager.h"

namespace Engine::GameObject
{
	//======================================================================================
	// 親子 : 正本は ObjectManager のヒエラルキー
	//======================================================================================
	Handle<BaseObject> BaseObject::GetParentHandle() const
	{
		return m_pObjectManager ? m_pObjectManager->GetParent(m_handle) : Handle<BaseObject>{};
	}

	const std::vector<Handle<BaseObject>>& BaseObject::GetChildHandles() const
	{
		if (m_pObjectManager) return m_pObjectManager->GetChildren(m_handle);

		// 足される前は空(静的なので寿命は安全)
		static const std::vector<Handle<BaseObject>> EMPTY = {};
		return EMPTY;
	}

	//======================================================================================
	// 行列
	//======================================================================================
	Math::Matrix BaseObject::CalcWorldMatrix() const
	{
		// 行ベクトルの掛け方なので、自分のローカルを左に置いて親を右から掛けていく
		Math::Matrix _world = CalcLocalMatrix();
		if (!m_pObjectManager) return _world;

		// 輪はヒエラルキーが作らせないので、根まで辿れば必ず止まる
		for (Handle<BaseObject> _parentHandle = GetParentHandle(); _parentHandle.IsValid(); _parentHandle = m_pObjectManager->GetParent(_parentHandle))
		{
			const BaseObject* _pParent = m_pObjectManager->GetBaseObject(_parentHandle);
			if (!_pParent) break;

			_world = _world * _pParent->CalcLocalMatrix();
		}
		return _world;
	}
}
