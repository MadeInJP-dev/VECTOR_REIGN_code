#include "AttachmentList.h"

#include "Engine/ECS/Schedule/SystemContext.h"	// ObjectContext が運ぶサービス群
#include "Engine/EditorField/EditorField.h"

#include "Application/Object/ObjectPicker.h"
#include "Application/Object/UI/Core/UIBase.h"
#include "Application/Object/UI/Core/UISelectable.h"
#include "Application/Object/UI/Widget/UIButton/UIButton.h"
#include "Application/Object/Scene/PlayerSpawner/PlayerSpawner.h"
#include "Application/Object/Sequence/Menu/GarageSequence/Attachment/AttachmentPoint/AttachmentPoint.h"
#include "Application/Object/Sequence/Menu/GarageSequence/Attachment/AttachmentPoint/AttachmentItem/AttachmentItemBase.h"
#include "Application/Object/Sequence/Menu/GarageSequence/Common/GarageDecoration.h"

//==========================================================================================
// AttachmentList
//
// ボタンの押下はコールバックの中で ObjectContext を持てないので、押された番号だけ覚えて次の更新で装備する。
// 機体の武器は「見せたい武器」(ホバー中のもの、無ければ装備中のもの)が変わったときだけ付け替える
//==========================================================================================
namespace App::Object::Garage
{
	namespace
	{
		// 一覧のボタンの飾りの名前
		constexpr const char* DECO_TITLE = "Title";			// 見出し(取り付け口の名前)
		constexpr const char* DECO_NAME = "Name";			// 武器の名前
		constexpr const char* DECO_ICON = "Icon";			// 武器の絵
		constexpr const char* DECO_BG = "Bg";				// 下地(装備中だけ濃くする)
		constexpr const char* DECO_EQUIPPED = "Equipped";	// 装備中の帯(装備中だけ出す)

		constexpr float BG_ALPHA_NORMAL = 0.15f;	// 下地の濃さ : ふつう
		constexpr float BG_ALPHA_EQUIPPED = 0.45f;	// 下地の濃さ : 装備中
	}

	//======================================================================================
	// 開く / 閉じる
	//======================================================================================
	void AttachmentList::Open(Engine::GameObject::ObjectContext& a_context, AttachmentPoint& a_point)
	{
		m_pPoint = &a_point;
		m_itemRevision = a_point.GetItemRevision();
		m_pHoverItem = nullptr;
		m_shownWeaponGUID = a_point.GetCurrentWeaponGUID();	// 機体には装備中の武器が付いている
		m_isShowingWeapon = false;
		m_clickedIndex = SIZE_MAX;

		SetPanelVisible(a_context, true);
		Refresh(a_context);
	}

	void AttachmentList::Close(Engine::GameObject::ObjectContext& a_context, PlayerSpawner* a_pSpawner)
	{
		// ホバーで付け替えて見せていたら、装備中の武器へ戻す
		if (m_pPoint && m_isShowingWeapon)
		{
			ShowWeapon(a_context, a_pSpawner, m_pPoint->GetCurrentWeaponGUID());
		}

		m_pPoint = nullptr;
		m_pHoverItem = nullptr;
		m_isShowingWeapon = false;
		m_clickedIndex = SIZE_MAX;
		SetPanelVisible(a_context, false);
	}

	//======================================================================================
	// 更新
	//======================================================================================
	bool AttachmentList::Tick(Engine::GameObject::ObjectContext& a_context, PlayerSpawner* a_pSpawner)
	{
		TryBindButtons(a_context);

		// 付け替えの動きは閉じた後も進める(閉じるときに装備中の武器へ戻す動きがある)
		if (a_context.pWorld) m_swapMotion.Tick(*a_context.pWorld, a_context.dt);

		if (!m_pPoint)
		{
			m_clickedIndex = SIZE_MAX;
			return false;
		}

		// 項目のアイテムが作り直された(エディターで足した・消した)ら、持っているポインタを捨てて流し込み直す
		if (m_itemRevision != m_pPoint->GetItemRevision())
		{
			m_itemRevision = m_pPoint->GetItemRevision();
			m_pHoverItem = nullptr;
			Refresh(a_context);
		}

		// 押された項目を装備する(出撃構成を書き換える)。装備中のものを押したときは変えないが、押したことは返す
		bool _isDecided = false;
		if (m_clickedIndex != SIZE_MAX)
		{
			const size_t _index = m_clickedIndex;
			m_clickedIndex = SIZE_MAX;
			_isDecided = (m_pPoint->GetItem(_index) != nullptr);
			if (m_pPoint->Equip(a_context, _index))
			{
				Refresh(a_context);
			}
		}

		// ホバー中のアイテム(ボタンの番号 = アイテムの番号)
		m_pHoverItem = m_pPoint->GetItem(FindHoverIndex(a_context));

		// 機体の武器を、ホバー中のもの(無ければ装備中のもの)に合わせる
		ShowWeapon(a_context, a_pSpawner, m_pHoverItem ? m_pHoverItem->GetEntry().prefabGUID : m_pPoint->GetCurrentWeaponGUID());

		return _isDecided;
	}

	//======================================================================================
	// ボタンへ押下時の処理を差し込む
	//--------------------------------------------------------------------------------------
	// ボタンは同じシーンの持ち物なので、このオブジェクトと寿命が尽きるのは一緒
	//======================================================================================
	void AttachmentList::TryBindButtons(Engine::GameObject::ObjectContext& a_context)
	{
		if (m_isBound) return;

		auto* _pObjectManager = a_context.pObjectManager;
		if (!_pObjectManager) return;

		for (size_t _i = 0; _i < m_itemButtonGUIDVec.size(); ++_i)
		{
			Picker::CheckFound<UIButton>(_pObjectManager, m_itemButtonGUIDVec[_i], "AttachmentList", "ItemButton");
			if (auto* _pButton = Picker::Find<UIButton>(_pObjectManager, m_itemButtonGUIDVec[_i]))
			{
				_pButton->SetOnClick([this, _i]() { m_clickedIndex = _i; });
			}
		}

		m_isBound = true;
	}

	//======================================================================================
	// 見出しと一覧のボタンへ中身を流し込む
	//======================================================================================
	void AttachmentList::Refresh(Engine::GameObject::ObjectContext& a_context)
	{
		if (!m_pPoint) return;

		SetDecorationText(a_context, m_titleGUID, DECO_TITLE, m_pPoint->GetMountLabel());

		const AttachmentItemBase* _pCurrent = m_pPoint->GetCurrentItem();
		for (size_t _i = 0; _i < m_itemButtonGUIDVec.size(); ++_i)
		{
			const Core::GUID& _buttonGUID = m_itemButtonGUIDVec[_i];
			auto* _pButton = Picker::Find<Engine::GameObject::BaseObject>(a_context.pObjectManager, _buttonGUID);
			if (!_pButton) continue;

			// 並べるアイテムが足りないボタンは隠す
			const AttachmentItemBase* _pItem = m_pPoint->GetItem(_i);
			_pButton->SetVisible(_pItem != nullptr);
			if (!_pItem) continue;

			const bool _isEquipped = (_pItem == _pCurrent);
			SetDecorationText(a_context, _buttonGUID, DECO_NAME, _pItem->GetEntry().name);
			SetDecorationImage(a_context, _buttonGUID, DECO_ICON, _pItem->GetEntry().iconGUID);
			SetDecorationAlpha(a_context, _buttonGUID, DECO_BG, _isEquipped ? BG_ALPHA_EQUIPPED : BG_ALPHA_NORMAL);
			SetDecorationVisible(a_context, _buttonGUID, DECO_EQUIPPED, _isEquipped);
		}

		if (m_pPoint->GetItemCount() > m_itemButtonGUIDVec.size())
		{
			ENGINE_WARNING("[AttachmentList] 一覧のボタンが足りません(アイテム %zu 件 / ボタン %zu 個)",
				m_pPoint->GetItemCount(), m_itemButtonGUIDVec.size());
		}
	}

	size_t AttachmentList::FindHoverIndex(Engine::GameObject::ObjectContext& a_context) const
	{
		if (!m_pPoint) return SIZE_MAX;

		for (size_t _i = 0; _i < m_itemButtonGUIDVec.size() && _i < m_pPoint->GetItemCount(); ++_i)
		{
			const auto* _pButton = Picker::Find<UISelectable>(a_context.pObjectManager, m_itemButtonGUIDVec[_i]);
			if (_pButton && _pButton->IsHovered()) return _i;
		}
		return SIZE_MAX;
	}

	//======================================================================================
	// 機体の武器を付け替えて見せる(出撃構成は変えない)
	//======================================================================================
	void AttachmentList::ShowWeapon(Engine::GameObject::ObjectContext& a_context, PlayerSpawner* a_pSpawner, const Core::GUID& a_weaponGUID)
	{
		if (!m_pPoint || !a_pSpawner || !a_context.pWorld) return;
		if (a_weaponGUID == m_shownWeaponGUID) return;

		// 付け替えられなくても覚え直す(毎フレーム付け替えを試し続けないように)
		m_shownWeaponGUID = a_weaponGUID;
		m_isShowingWeapon = true;

		// 古い武器は消さずに受け取り、抜けていく動きを見せてから消す
		const Component::EWeaponMount _mount = m_pPoint->GetMount();
		Engine::ECS::Entity _oldWeapon = Engine::ECS::Limits::INVALID_ENTITY;
		if (!a_pSpawner->ReplaceWeapon(a_context, _mount, a_weaponGUID, &_oldWeapon))
		{
			ENGINE_WARNING("[AttachmentList] 機体の武器を付け替えられませんでした : %s", a_weaponGUID.String().c_str());
		}
		m_swapMotion.Begin(*a_context.pWorld, a_pSpawner->GetMountEntity(_mount), _oldWeapon, a_pSpawner->GetWeaponEntity(_mount));
	}

	//======================================================================================
	// 解放 : 動きの途中で消えても武器が縮んだまま残らないように終わらせる
	//======================================================================================
	void AttachmentList::Release(Engine::GameObject::ObjectContext& a_context)
	{
		if (a_context.pWorld) m_swapMotion.Finish(*a_context.pWorld);
	}

	void AttachmentList::SetPanelVisible(Engine::GameObject::ObjectContext& a_context, bool a_isVisible)
	{
		if (auto* _pPanel = Picker::Find<Engine::GameObject::BaseObject>(a_context.pObjectManager, m_listPanelGUID))
		{
			_pPanel->SetVisible(a_isVisible);
		}
	}

	//======================================================================================
	// シリアライズ
	//======================================================================================
	void AttachmentList::Archive(Engine::Persistence::Archive& a_ar, Engine::GameObject::ObjectContext& /*a_context*/)
	{
		a_ar.GUIDField("ListPanelGUID", m_listPanelGUID);
		a_ar.GUIDField("ListTitleGUID", m_titleGUID);
		a_ar.GUIDVectorField("ListItemGUIDs", m_itemButtonGUIDVec);

		if (a_ar.IsLoading())
		{
			// 指し先が変わったので差し込み直す
			m_isBound = false;
			m_pPoint = nullptr;
			m_pHoverItem = nullptr;
		}
	}

	//======================================================================================
	// インスペクター
	//======================================================================================
	void AttachmentList::DrawInspector(Engine::GameObject::ObjectContext& a_context)
	{
		auto* _pObjectManager = a_context.pObjectManager;

		Engine::EditorField::Header("State");
		Engine::EditorField::Value("Open", "%s", m_pPoint ? m_pPoint->GetMountLabel() : "(closed)");

		Engine::EditorField::Header("UI");
		Picker::DrawCombo<Engine::GameObject::BaseObject>("ListPanel", _pObjectManager, m_listPanelGUID);
		Engine::EditorField::Tooltip("一覧をまとめた入れ物。開いている間だけ出す");
		Picker::DrawCombo<UIBase>("Title", _pObjectManager, m_titleGUID);
		if (Picker::DrawList<UIButton>("ItemButtons", _pObjectManager, m_itemButtonGUIDVec)) m_isBound = false;
		Engine::EditorField::HelpText("ボタンの飾り : Name(武器名) / Icon(画像) / Bg(下地) / Equipped(装備中の帯)。見出しの飾り : Title");
	}
}
