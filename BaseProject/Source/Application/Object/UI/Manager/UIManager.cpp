#include "UIManager.h"

#include "Engine/GameObject/ObjectManager/ObjectManager.h"
#include "Application/Object/UI/Core/UISelectable.h"
#include "Application/Object/UI/Core/UIInteraction.h"	// カーソルの位置(UI の座標)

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
		std::erase(m_handles, a_handle);
	}

	//======================================================================================
	// 手前からの並び
	//--------------------------------------------------------------------------------------
	// 描画は UI を更新の並び(ヒエラルキーの段ごと : 根 → 子 → 孫)の順に積み、
	// Z順で安定に並べ替えて小さいほうから描く(DrawLists::SortUIByLayer)。
	// 同じ並びを作り、逆から見れば「手前から」になる
	//======================================================================================
	void UIManager::CollectFrontToBack(std::vector<UIBase*>& a_outUIs) const
	{
		a_outUIs.clear();
		if (!m_pObjectManager || m_handles.empty()) return;

		const std::unordered_set<Engine::GameObject::ObjectHandle> _registeredSet(m_handles.begin(), m_handles.end());

		struct Entry
		{
			UIBase* pUI = nullptr;
			float layer = 0.0f;
		};
		std::vector<Entry> _entries = {};
		_entries.reserve(m_handles.size());

		// 描かれる順(奥 → 手前の元になる並び)
		for (const std::vector<Engine::GameObject::ObjectHandle>& _layer : m_pObjectManager->GetHierarchy().GetUpdateLayers())
		{
			for (const Engine::GameObject::ObjectHandle& _handle : _layer)
			{
				if (!_registeredSet.contains(_handle)) continue;

				UIBase* _pUI = m_pObjectManager->RefObjectAs<UIBase>(_handle);
				if (!_pUI) continue;
				_entries.push_back({ _pUI, _pUI->CalcWorldAnchor().layer });
			}
		}

		// 後に描かれるものから並べ、Z順の大きい順へ安定に並べ替える
		std::reverse(_entries.begin(), _entries.end());
		std::stable_sort(_entries.begin(), _entries.end(),
			[](const Entry& a_lhs, const Entry& a_rhs) { return a_lhs.layer > a_rhs.layer; });

		a_outUIs.reserve(_entries.size());
		for (const Entry& _entry : _entries) a_outUIs.push_back(_entry.pUI);
	}

	//======================================================================================
	// 当たり判定
	//--------------------------------------------------------------------------------------
	// 全員に聞いてから決める(反応する UI は聞かれたときに「内側か」を自分へ入れるので、
	// 途中で打ち切らずに全員へ聞く)。
	//   ・押している最中(占有)の UI があれば、手前のものより優先する
	//     (押したまま手を滑らせただけで、下の UI が光り始めるのを止める)
	//   ・無ければ、手前から見て最初に内側だった UI が受け取る
	//======================================================================================
	void UIManager::ResolveCursor(Engine::GameObject::ObjectContext& a_context)
	{
		if (m_resolvedFrameIndex == a_context.frameIndex) return;
		m_resolvedFrameIndex = a_context.frameIndex;
		m_pCursorOwner = nullptr;

		// カーソルの位置が取れない(最小化中など)フレームは、誰も受け付けない
		Math::Vector2 _cursorPos = {};
		const bool _hasCursor = UIInteraction::CalcCursorUIPos(a_context, _cursorPos);
		const Math::Vector2* _pCursorPos = _hasCursor ? &_cursorPos : nullptr;

		CollectFrontToBack(m_frontToBackWork);

		const UIBase* _pCaptureOwner = nullptr;
		const UIBase* _pInsideOwner = nullptr;
		for (UIBase* _pUI : m_frontToBackWork)
		{
			const UICursorQuery _query = _pUI->QueryCursor(a_context, _pCursorPos);
			if (!_query.isReceivable) continue;

			if (_query.isCapture && !_pCaptureOwner) _pCaptureOwner = _pUI;
			if (_query.isInside && !_pInsideOwner) _pInsideOwner = _pUI;
		}

		m_pCursorOwner = _pCaptureOwner ? _pCaptureOwner : _pInsideOwner;
	}

	bool UIManager::IsCursorOwner(uint64_t a_frameIndex, const void* a_pUI) const
	{
		return a_pUI != nullptr && m_resolvedFrameIndex == a_frameIndex && m_pCursorOwner == a_pUI;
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

		// 今カーソルを受け取っている UI(押しても反応しない UI が手前で塞いでいないかを見る)
		const UIBase* _pOwner = nullptr;
		for (const UIBase* _pUI : _uis)
		{
			if (_pUI == m_pCursorOwner) _pOwner = _pUI;
		}
		Engine::EditorField::Value("Cursor", "%s", _pOwner ? _pOwner->GetName().c_str() : "(none)");

		if (!Engine::EditorField::CollapsingHeader("Front To Back")) return;

		Engine::EditorField::HelpText("手前から順。layer は親込みの画面での値。V = 出ている、S = 反応する(UISelectable)・B = 遮るだけ、H = 当たり判定を受ける、* = カーソルを受け取っている");
		const Engine::GameObject::ObjectContext* _pContext = m_pObjectManager ? &m_pObjectManager->RefObjectContext() : nullptr;
		for (const UIBase* _pUI : _uis)
		{
			const bool _isVisible = _pContext && _pUI->IsVisibleInHierarchy(*_pContext);
			Engine::EditorField::Text("%8.2f  %s%s%s%s  %s",
				_pUI->CalcWorldAnchor().layer,
				_isVisible ? "V" : "-",
				Core::TypeInfo::Cast<const UISelectable>(_pUI) ? "S" : (_pUI->IsCursorBlocker() ? "B" : "-"),
				_pUI->IsHitTarget() ? "H" : "-",
				(_pUI == m_pCursorOwner) ? "*" : " ",
				_pUI->GetName().c_str());
		}
	}
}

void Engine::ECS::ResourceTraits<App::Object::UIManager>::Edit(Engine::ECS::ResourceEditContext& a_context)
{
	Engine::EditorField::RefValue<App::Object::UIManager>(a_context.pData).DrawDebug();
}
