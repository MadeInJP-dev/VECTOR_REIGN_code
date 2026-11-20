#include "UIManager.h"

#include "Engine/GameObject/ObjectManager/ObjectManager.h"
#include "Application/Object/UI/Core/UISelectable.h"

namespace App::Object
{
	//======================================================================================
	// 一覧への出し入れ
	//======================================================================================
	void UIManager::Register(Engine::GameObject::ObjectManager& a_objectManager, const Engine::GameObject::ObjectHandle& a_handle)
	{
		if (!a_handle.IsValid()) return;

		m_pObjectManager = &a_objectManager;
		if (std::find(m_handles.begin(), m_handles.end(), a_handle) != m_handles.end()) return;
		m_handles.push_back(a_handle);
	}

	void UIManager::Unregister(const Engine::GameObject::ObjectHandle& a_handle)
	{
		// 名乗った順を崩さないよう、詰めて外す(順は同じ Z順のときの手前・奥に使う)
		std::erase(m_handles, a_handle);
	}

	//======================================================================================
	// 手前からの並び
	//======================================================================================
	void UIManager::CollectFrontToBack(std::vector<UIBase*>& a_outUIs) const
	{
		a_outUIs.clear();
		if (!m_pObjectManager) return;

		struct Entry
		{
			UIBase* pUI = nullptr;
			float layer = 0.0f;
		};
		std::vector<Entry> _entries = {};
		_entries.reserve(m_handles.size());

		for (const Engine::GameObject::ObjectHandle& _handle : m_handles)
		{
			UIBase* _pUI = m_pObjectManager->RefObjectAs<UIBase>(_handle);
			if (!_pUI) continue;
			_entries.push_back({ _pUI, _pUI->CalcWorldAnchor().layer });
		}

		// 名乗った順の逆から並べ、Z順で安定に並べ替える : 同じ Z順なら後から名乗ったほうが手前に来る
		std::reverse(_entries.begin(), _entries.end());
		std::stable_sort(_entries.begin(), _entries.end(),
			[](const Entry& a_lhs, const Entry& a_rhs) { return a_lhs.layer > a_rhs.layer; });

		a_outUIs.reserve(_entries.size());
		for (const Entry& _entry : _entries) a_outUIs.push_back(_entry.pUI);
	}

	//======================================================================================
	// エディター用の一覧
	//======================================================================================
	void UIManager::DrawDebug() const
	{
		std::vector<UIBase*> _uis = {};
		CollectFrontToBack(_uis);

		Engine::EditorField::Value("Registered", "%zu", m_handles.size());
		if (_uis.size() != m_handles.size())
		{
			// 引けないものが残っている = Release を通らずに消えた UI がある
			Engine::EditorField::WarningText("Unresolved : %zu", m_handles.size() - _uis.size());
		}

		if (!Engine::EditorField::CollapsingHeader("Front To Back")) return;

		Engine::EditorField::HelpText("手前から順。layer は親込みの画面での値。V = 出ている、S = 反応する(UISelectable)・B = 遮るだけ、H = 当たり判定を受ける");
		const Engine::GameObject::ObjectContext* _pContext = m_pObjectManager ? &m_pObjectManager->RefObjectContext() : nullptr;
		for (const UIBase* _pUI : _uis)
		{
			const bool _isVisible = _pContext && _pUI->IsVisibleInHierarchy(*_pContext);
			Engine::EditorField::Text("%8.2f  %s%s%s  %s",
				_pUI->CalcWorldAnchor().layer,
				_isVisible ? "V" : "-",
				Core::TypeInfo::Cast<const UISelectable>(_pUI) ? "S" : (_pUI->IsCursorBlocker() ? "B" : "-"),
				_pUI->IsHitTarget() ? "H" : "-",
				_pUI->GetName().c_str());
		}
	}
}

void Engine::ECS::ResourceTraits<App::Object::UIManager>::Edit(Engine::ECS::ResourceEditContext& a_context)
{
	Engine::EditorField::RefValue<App::Object::UIManager>(a_context.pData).DrawDebug();
}
