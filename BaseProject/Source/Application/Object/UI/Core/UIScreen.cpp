#include "UIScreen.h"

#include "Engine/ECS/World/World.h"
#include "Engine/GameObject/ObjectManager/ObjectManager.h"
#include "Engine/EditorField/EditorField.h"

#include "Application/Object/UI/Manager/UIManager.h"

namespace App::Object
{
	//======================================================================================
	// 初期化と解放
	//======================================================================================
	void UIScreen::Awake(Engine::GameObject::ObjectContext& a_context)
	{
		UIBase::Awake(a_context);

		// シーンに出ている状態で保存されたパネルは、開いたものとして積み直す
		if (IsVisible()) NotifyManager(true);
	}

	void UIScreen::Release(Engine::GameObject::ObjectContext& a_context)
	{
		NotifyManager(false);
		UIBase::Release(a_context);
	}

	//======================================================================================
	// 開く・閉じる
	//======================================================================================
	void UIScreen::SetVisible(bool a_isVisible)
	{
		if (IsVisible() == a_isVisible) return;

		UIBase::SetVisible(a_isVisible);
		NotifyManager(a_isVisible);
	}

	void UIScreen::NotifyManager(bool a_isOpen)
	{
		Engine::GameObject::ObjectManager* _pObjectManager = RefObjectManager();
		if (!_pObjectManager) return;

		Engine::ECS::World* _pWorld = _pObjectManager->RefObjectContext().pWorld;
		if (!_pWorld || !_pWorld->HasResource<UIManager>()) return;

		UIManager& _manager = _pWorld->RefResource<UIManager>();
		if (a_isOpen)	_manager.OnScreenOpened(GetHandle());
		else			_manager.OnScreenClosed(GetHandle());
	}

	//======================================================================================
	// アーカイブ
	//======================================================================================
	void UIScreen::Archive(Engine::Persistence::Archive& a_ar, Engine::GameObject::ObjectContext& a_context)
	{
		UIBase::Archive(a_ar, a_context);

		// ここから下は UIScreen のぶん。足すときはこの区切りの末尾へ
		Engine::Persistence::ArchiveSection _section(a_ar, "UIScreen");

		a_ar.Field("IsModal", m_isModal);
		a_ar.Field("IsCloseOnBack", m_isCloseOnBack);
	}

	//======================================================================================
	// インスペクター
	//======================================================================================
	void UIScreen::DrawInspector(Engine::GameObject::ObjectContext& a_context)
	{
		Engine::EditorField::Header("Screen");

		Engine::EditorField::Field("Modal", m_isModal);
		Engine::EditorField::Tooltip("一番上に開いている間、このパネルの中に無い UI へカーソルと項目移動を渡さない(確認の窓・横のメニュー)。画面の土台になるパネルは切る");

		Engine::EditorField::Field("CloseOnBack", m_isCloseOnBack);
		Engine::EditorField::Tooltip("戻る(UIManager::Back)で閉じるか。進行役が自分の状態と合わせて閉じるものは切る");

		// 積み重ねのどこに居るか
		if (a_context.pWorld && a_context.pWorld->HasResource<UIManager>())
		{
			const int _depth = a_context.pWorld->GetResource<UIManager>().FindScreenDepth(GetHandle());
			if (_depth < 0)			Engine::EditorField::Value("Stack", "%s", "閉じている");
			else if (_depth == 0)	Engine::EditorField::Value("Stack", "%s", "一番上");
			else					Engine::EditorField::Value("Stack", "上から %d 番目", _depth + 1);
		}

		UIBase::DrawInspector(a_context);
	}
}
