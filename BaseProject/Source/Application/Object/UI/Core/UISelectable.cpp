#include "UISelectable.h"

#include "Engine/ECS/Schedule/SystemContext.h"	// ObjectContext が運ぶサービス群
#include "Engine/GameObject/ObjectManager/ObjectManager.h"	// 項目移動の前・次を GUID で引く
#include "Engine/ECS/World/World.h"
#include "Application/Object/UI/Manager/UIManager.h"		// 当たり判定を解かせる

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
	// カーソルへの答え
	//--------------------------------------------------------------------------------------
	// 受け取り手の決め方は UIManager::ResolveCursor。
	// 受け付けないフレームは「内側」も落とす(反応しない UI が見えない蓋にならないように)
	//======================================================================================
	UICursorQuery UISelectable::QueryCursor(Engine::GameObject::ObjectContext& a_context, const Math::Vector2* a_pCursorPos)
	{
		UICursorQuery _query = {};
		_query.isReceivable = a_pCursorPos && IsHitTarget() && m_interaction.IsReceivable(a_context, IsVisibleInHierarchy(a_context));
		_query.isInside = _query.isReceivable && IsPointInsideSelf(*a_pCursorPos);

		// 押している最中は、カーソルが外れても持ち続ける。
		// 押したまま手を滑らせただけで下の UI が光り始めるのを止めるため
		// (押し切りが成立するかどうかは Advance が「内側か」で見ている)
		_query.isCapture = _query.isReceivable && m_interaction.isPressStartedInside;

		m_interaction.isCursorInside = _query.isInside;
		return _query;
	}

	//======================================================================================
	// 更新 : 当たり判定を解かせ、押下を進めてから、飾りと演出を進める
	//--------------------------------------------------------------------------------------
	// 当たり判定はこのフレームで最初に来た UI が UIManager に解かせる(2回目からは何もしない)。
	// 先に押下を進めるのは、飾りの反応がこのフレームの状態(乗った・押した)を見るため
	//======================================================================================
	void UISelectable::Update(Engine::GameObject::ObjectContext& a_context)
	{
		if (a_context.pWorld && a_context.pWorld->HasResource<UIManager>())
		{
			a_context.pWorld->RefResource<UIManager>().ResolveCursor(a_context);
		}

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
