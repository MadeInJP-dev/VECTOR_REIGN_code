//==========================================================================================
// UISelectable のエディター用の処理(インスペクター)
//
// UIBase::DrawInspector が、置き場所の後ろ・演出の手前で DrawSelectableInspector を呼ぶ。
// 中身の編集欄は UIInteraction が持ち、ここは並べるのと、他の UI を触るもの(項目移動の向かい側)を足す
//==========================================================================================
#include "UISelectable.h"

#include "Engine/ECS/Schedule/SystemContext.h"	// ObjectContext が運ぶサービス群
#include "Engine/EditorField/EditorField.h"

#include "Application/Object/Core/ObjectPicker.h"	// 項目移動の前・次を選ぶコンボ

namespace App::Object
{
	void UISelectable::DrawSelectableInspector(Engine::GameObject::ObjectContext& a_context)
	{
		DrawInteractionInspector(a_context);
		DrawNavigationInspector(a_context);
	}

	//======================================================================================
	// カーソルへの反応
	//======================================================================================
	void UISelectable::DrawInteractionInspector(Engine::GameObject::ObjectContext& a_context)
	{
		Engine::EditorField::Header("Interaction");

		m_interaction.DrawSettingsInspector();

		//----------------------------------------------------------------------
		// 当たり判定の状態
		//
		// 押せる UI なのに当たる場所が無い、が分かるようにする
		//----------------------------------------------------------------------
		if (!IsHitTarget())
		{
			Engine::EditorField::WarningText("Hit : HitTarget が切れているのでカーソルに反応しません");
		}
		else if (!GetDecoration().HasHitBody())
		{
			Engine::EditorField::ErrorText("Hit : なし");
			Engine::EditorField::HelpText("ボディ(Hit Body)を持つ飾りがありません。飾りのどれかに Hit Body を付けてください");
		}
		else
		{
			Engine::EditorField::Value("Hit", "%s", "飾りのボディ(シーンビューの緑の枠)");
		}

		m_interaction.DrawSoundInspector(a_context);

		// 重なりの取り合いの結果。
		// 「矩形には入っているのに反応しない」の原因がここだと分かるようにする
		if (m_interaction.isCursorInside && !m_interaction.IsCursorOwner(a_context, this))
		{
			Engine::EditorField::WarningText("Cursor : 手前の別UIに取られています(Layer %.1f)", CalcWorldTransform().layer);
		}
	}

	//======================================================================================
	// 項目移動の前・次・左・右
	//--------------------------------------------------------------------------------------
	// 片側だけつなぎ忘れないように、指した相手の向かい側(Next を選んだら相手の Prev)も
	// この UI へ向ける。指し替えたときは、前に指していた相手の向かい側が自分なら外す。
	// 最後の Next を最初へ向ければ、端で止まらずに一周する
	//======================================================================================
	void UISelectable::DrawNavigationInspector(Engine::GameObject::ObjectContext& a_context)
	{
		auto* _pObjectManager = a_context.pObjectManager;

		Engine::EditorField::Header("Navigation");
		Engine::EditorField::HelpText("キー・パッドで選ぶときの前と次。選択を動かすのは UINavigationGroup(最初の UI を指す)");

		// ---- 前 ----
		Core::GUID _prevGUID = m_interaction.navPrevGUID;
		if (Picker::DrawCombo<UISelectable>("Prev", _pObjectManager, _prevGUID))
		{
			UISelectable* _pOld = FindSelectable(a_context, m_interaction.navPrevGUID);
			if (_pOld && _pOld != this && _pOld->GetNavNextGUID() == GetGUID()) _pOld->SetNavNextGUID({});

			m_interaction.navPrevGUID = _prevGUID;

			UISelectable* _pNew = FindSelectable(a_context, _prevGUID);
			if (_pNew && _pNew != this) _pNew->SetNavNextGUID(GetGUID());
		}
		Engine::EditorField::Tooltip("上・LB で移る先(Left が空なら左も)。選んだ UI の Next はこの UI になる。空なら「Next がこの UI」のものを前とみなす");

		// ---- 次 ----
		Core::GUID _nextGUID = m_interaction.navNextGUID;
		if (Picker::DrawCombo<UISelectable>("Next", _pObjectManager, _nextGUID))
		{
			UISelectable* _pOld = FindSelectable(a_context, m_interaction.navNextGUID);
			if (_pOld && _pOld != this && _pOld->GetNavPrevGUID() == GetGUID()) _pOld->SetNavPrevGUID({});

			m_interaction.navNextGUID = _nextGUID;

			UISelectable* _pNew = FindSelectable(a_context, _nextGUID);
			if (_pNew && _pNew != this) _pNew->SetNavPrevGUID(GetGUID());
		}
		Engine::EditorField::Tooltip("下・Tab で移る先(Right が空なら右も)。選んだ UI の Prev はこの UI になる");

		// ---- 左・右 ----
		// 上下と違って向かい側は付けない(一覧の項目どれからでも同じ詳細へ移る、のように多対1になるため)
		Picker::DrawCombo<UISelectable>("Left", _pObjectManager, m_interaction.navLeftGUID);
		Engine::EditorField::Tooltip("左で移る先。空なら Prev へ移る。自分を選ぶと左へは動かない(端で止まる)");

		Picker::DrawCombo<UISelectable>("Right", _pObjectManager, m_interaction.navRightGUID);
		Engine::EditorField::Tooltip("右で移る先。空なら Next へ移る。自分を選ぶと右へは動かない(端で止まる)");

		// ---- つなぎ方の間違い ----
		// 左右は「自分 = 端で止まる」なので、自分を指していても間違いにしない
		auto _warnLink = [&](const char* a_label, const Core::GUID& a_guid, bool a_isSelfAllowed = false)
			{
				if (!a_guid.IsValid()) return;

				const UIBase* _pTarget = FindUI(a_context, a_guid);
				if (!_pTarget)						Engine::EditorField::WarningText("%s : シーンに無い UI を指しています", a_label);
				else if (_pTarget == this)
				{
					if (a_isSelfAllowed)			Engine::EditorField::HelpText("%s : 自分(この向きへは動かない)", a_label);
					else							Engine::EditorField::WarningText("%s : 自分を指しています", a_label);
				}
				else if (!Core::TypeInfo::Cast<const UISelectable>(_pTarget))
				{
					Engine::EditorField::WarningText("%s : 反応しない UI です(選べません)", a_label);
				}
			};
		_warnLink("Prev", m_interaction.navPrevGUID);
		_warnLink("Next", m_interaction.navNextGUID);
		_warnLink("Left", m_interaction.navLeftGUID, true);
		_warnLink("Right", m_interaction.navRightGUID, true);
	}
}
