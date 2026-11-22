#include "UIManager.h"

#include "Engine/GameObject/ObjectManager/ObjectManager.h"
#include "Application/Object/UI/Core/UISelectable.h"
#include "Application/Object/UI/Core/UIScreen.h"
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
				_entries.push_back({ _pUI, _pUI->CalcWorldTransform().layer });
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
			// モーダルのパネルに塞がれている UI にはカーソルを見せない(「内側」も落ちる)
			const Math::Vector2* _pQueryPos = IsBlockedByModal(_pUI) ? nullptr : _pCursorPos;
			const UICursorQuery _query = _pUI->QueryCursor(a_context, _pQueryPos);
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
	// パネルの積み重ね
	//--------------------------------------------------------------------------------------
	// 開く・閉じるは表示の切り替えで行い、積み重ねはパネルからの知らせ(OnScreenOpened / Closed)で動く。
	// こうしておけば、進行役が SetVisible で直接出し入れしても積み重ねがずれない
	//======================================================================================
	void UIManager::Open(UIScreen& a_screen)
	{
		a_screen.SetVisible(true);

		// もう出ていたパネルを開き直したときも、一番上へ持ってくる
		OnScreenOpened(a_screen.GetHandle());
	}

	void UIManager::Close(UIScreen& a_screen)
	{
		a_screen.SetVisible(false);
	}

	bool UIManager::Back()
	{
		if (!m_pObjectManager) return false;

		for (auto _it = m_screenStack.rbegin(); _it != m_screenStack.rend(); ++_it)
		{
			UIScreen* _pScreen = m_pObjectManager->RefObjectAs<UIScreen>(*_it);
			if (!IsScreenShown(_pScreen)) continue;

			if (_pScreen->IsCloseOnBack())
			{
				Close(*_pScreen);
				return true;
			}

			// モーダルより下は見えていない扱い : 戻るで閉じない
			if (_pScreen->IsModal()) return false;
		}
		return false;
	}

	bool UIManager::CanBack() const
	{
		if (!m_pObjectManager) return false;

		for (auto _it = m_screenStack.rbegin(); _it != m_screenStack.rend(); ++_it)
		{
			const UIScreen* _pScreen = m_pObjectManager->RefObjectAs<UIScreen>(*_it);
			if (!IsScreenShown(_pScreen)) continue;

			if (_pScreen->IsCloseOnBack()) return true;
			if (_pScreen->IsModal()) return false;
		}
		return false;
	}

	UIScreen* UIManager::FindTopScreen() const
	{
		if (!m_pObjectManager) return nullptr;

		for (auto _it = m_screenStack.rbegin(); _it != m_screenStack.rend(); ++_it)
		{
			UIScreen* _pScreen = m_pObjectManager->RefObjectAs<UIScreen>(*_it);
			if (IsScreenShown(_pScreen)) return _pScreen;
		}
		return nullptr;
	}

	bool UIManager::IsBlockedByModal(const Engine::GameObject::BaseObject* a_pObject) const
	{
		if (!a_pObject || !m_pObjectManager) return false;

		// 上から見て、最初のモーダルのパネルまでを「触れるパネル」とする
		for (auto _it = m_screenStack.rbegin(); _it != m_screenStack.rend(); ++_it)
		{
			const UIScreen* _pScreen = m_pObjectManager->RefObjectAs<UIScreen>(*_it);
			if (!IsScreenShown(_pScreen)) continue;

			if (IsUnder(a_pObject, *_it)) return false;
			if (_pScreen->IsModal()) return true;
		}
		return false;
	}

	int UIManager::FindScreenDepth(const Engine::GameObject::ObjectHandle& a_handle) const
	{
		for (size_t _i = 0; _i < m_screenStack.size(); ++_i)
		{
			if (m_screenStack[m_screenStack.size() - 1 - _i] == a_handle) return static_cast<int>(_i);
		}
		return -1;
	}

	void UIManager::OnScreenOpened(const Engine::GameObject::ObjectHandle& a_handle)
	{
		if (!a_handle.IsValid()) return;

		std::erase(m_screenStack, a_handle);
		m_screenStack.push_back(a_handle);
	}

	void UIManager::OnScreenClosed(const Engine::GameObject::ObjectHandle& a_handle)
	{
		std::erase(m_screenStack, a_handle);
	}

	// 積まれていても、上の親が隠れていて実際には出ていないパネルは数えない
	// (出ていない窓が裏を塞いだり、戻るで閉じられたりしないように)
	bool UIManager::IsScreenShown(const UIScreen* a_pScreen) const
	{
		return a_pScreen && m_pObjectManager && a_pScreen->IsVisibleInHierarchy(m_pObjectManager->RefObjectContext());
	}

	bool UIManager::IsUnder(const Engine::GameObject::BaseObject* a_pObject, const Engine::GameObject::ObjectHandle& a_rootHandle) const
	{
		// 親は ObjectHierarchy が輪を作らせないので、根まで辿れば必ず止まる
		for (Engine::GameObject::ObjectHandle _handle = a_pObject->GetHandle(); _handle.IsValid(); _handle = m_pObjectManager->GetParent(_handle))
		{
			if (_handle == a_rootHandle) return true;
		}
		return false;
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

		// 開いているパネル(上から)
		if (m_pObjectManager)
		{
			Engine::EditorField::Value("Screens", "%zu", m_screenStack.size());
			for (auto _it = m_screenStack.rbegin(); _it != m_screenStack.rend(); ++_it)
			{
				const UIScreen* _pScreen = m_pObjectManager->RefObjectAs<UIScreen>(*_it);
				if (!_pScreen) continue;
				Engine::EditorField::BulletText("%s%s%s", _pScreen->GetName().c_str(),
					_pScreen->IsModal() ? "  [Modal]" : "", _pScreen->IsCloseOnBack() ? "  [Back]" : "");
			}
		}

		if (!Engine::EditorField::CollapsingHeader("Front To Back")) return;

		Engine::EditorField::HelpText("手前から順。layer は親込みの画面での値。V = 出ている、S = 反応する(UISelectable)・B = 遮るだけ、H = 当たり判定を受ける、* = カーソルを受け取っている");
		const Engine::GameObject::ObjectContext* _pContext = m_pObjectManager ? &m_pObjectManager->RefObjectContext() : nullptr;
		for (const UIBase* _pUI : _uis)
		{
			const bool _isVisible = _pContext && _pUI->IsVisibleInHierarchy(*_pContext);
			Engine::EditorField::Text("%8.2f  %s%s%s%s  %s",
				_pUI->CalcWorldTransform().layer,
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
