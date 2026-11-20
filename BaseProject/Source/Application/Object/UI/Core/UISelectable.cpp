#include "UISelectable.h"

#include "Engine/ECS/Schedule/SystemContext.h"	// ObjectContext が運ぶサービス群
#include "Engine/GameObject/ObjectManager/ObjectManager.h"	// 項目移動の前・次を GUID で引く

namespace App::Object
{
	//======================================================================================
	// 解放
	//======================================================================================
	void UISelectable::Release(Engine::GameObject::ObjectContext& a_context)
	{
		m_interaction.ReleaseSounds(a_context);
		UIBase::Release(a_context);
	}

	//======================================================================================
	// 名乗り
	//--------------------------------------------------------------------------------------
	// 名乗りそのものと、受け取り手の決め方は UIInteraction / UICursorResource
	//======================================================================================
	void UISelectable::ClaimCursor(Engine::GameObject::ObjectContext& a_context)
	{
		bool _isReceivable = m_interaction.IsReceivable(a_context, IsVisibleInHierarchy(a_context));

		Math::Vector2 _cursorPos = {};
		bool _isInside = false;
		if (_isReceivable)
		{
			// カーソルの位置が取れない(最小化中など)フレームは名乗らない
			_isReceivable = UIInteraction::CalcCursorUIPos(a_context, _cursorPos);
			if (_isReceivable) _isInside = IsPointInsideSelf(_cursorPos);
		}

		// 取り合いは画面での Z順(親の Z順込み)で比べる
		m_interaction.ClaimCursor(a_context, this, CalcWorldAnchor().layer, _isReceivable, _isInside);
	}

	//======================================================================================
	// 更新 : 押下を進めてから、飾りと演出を進める
	//--------------------------------------------------------------------------------------
	// 先に押下を進めるのは、飾りの反応がこのフレームの状態(乗った・押した)を見るため
	//======================================================================================
	void UISelectable::Update(Engine::GameObject::ObjectContext& a_context)
	{
		const bool _isReceivable = m_interaction.IsReceivable(a_context, IsVisibleInHierarchy(a_context));
		m_interaction.Advance(a_context, this, _isReceivable);

		UIBase::Update(a_context);
	}

	//======================================================================================
	// 項目移動の前・次・左・右
	//======================================================================================
	UISelectable* UISelectable::FindNavPrev(const Engine::GameObject::ObjectContext& a_context) const
	{
		return FindSelectable(a_context, GetNavPrevGUID());
	}

	UISelectable* UISelectable::FindNavNext(const Engine::GameObject::ObjectContext& a_context) const
	{
		return FindSelectable(a_context, GetNavNextGUID());
	}

	UISelectable* UISelectable::FindNavLeft(const Engine::GameObject::ObjectContext& a_context) const
	{
		return FindSelectable(a_context, GetNavLeftGUID());
	}

	UISelectable* UISelectable::FindNavRight(const Engine::GameObject::ObjectContext& a_context) const
	{
		return FindSelectable(a_context, GetNavRightGUID());
	}

	// ポインタは持たずに毎回引く。相手が消されたときに古いポインタを踏まないように
	UISelectable* UISelectable::FindSelectable(const Engine::GameObject::ObjectContext& a_context, const Core::GUID& a_guid)
	{
		if (!a_context.pObjectManager || !a_guid.IsValid()) return nullptr;

		return Core::TypeInfo::Cast<UISelectable>(a_context.pObjectManager->FindByGUID(a_guid));
	}

	//======================================================================================
	// シリアライズ
	//--------------------------------------------------------------------------------------
	// 区切りの中は並び順で読むので、追加は必ず末尾へ。
	// JSON では区切りが入れ子にならないので、項目名は UIBase・派生のものとぶつけないこと
	//======================================================================================
	void UISelectable::Archive(Engine::Persistence::Archive& a_ar, Engine::GameObject::ObjectContext& a_context)
	{
		UIBase::Archive(a_ar, a_context);

		Engine::Persistence::ArchiveSection _section(a_ar, "UISelectable");

		// カーソルへの反応(押下のアクション・触れるか・音)
		m_interaction.ArchiveSettings(a_ar);

		// 項目移動の前・次・左・右の UI
		a_ar.GUIDField("NavPrevGUID", m_interaction.navPrevGUID);
		a_ar.GUIDField("NavNextGUID", m_interaction.navNextGUID);
		a_ar.GUIDField("NavLeftGUID", m_interaction.navLeftGUID);
		a_ar.GUIDField("NavRightGUID", m_interaction.navRightGUID);
	}
}
