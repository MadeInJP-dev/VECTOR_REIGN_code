#include "UIElement.h"

#include "Engine/EditorField/EditorField.h"

namespace App::Object
{
	//======================================================================================
	// カーソルを遮るか
	//======================================================================================
	void UIElement::SetBlockCursor(bool a_isBlock)
	{
		m_isBlockCursor = a_isBlock;

		// 遮るなら当たり判定も受ける(当たる場所は飾りのボディで決める)
		SetHitTarget(a_isBlock);
	}

	//======================================================================================
	// アーカイブ
	//======================================================================================
	void UIElement::Archive(Engine::Persistence::Archive& a_ar, Engine::GameObject::ObjectContext& a_context)
	{
		UIBase::Archive(a_ar, a_context);

		// ここから下は UIElement のぶん。足すときはこの区切りの末尾へ
		Engine::Persistence::ArchiveSection _section(a_ar, "UIElement");

		a_ar.Field("IsBlockCursor", m_isBlockCursor);
	}

	//======================================================================================
	// インスペクター
	//======================================================================================
	void UIElement::DrawInspector(Engine::GameObject::ObjectContext& a_context)
	{
		Engine::EditorField::Header("Element");

		bool _isBlock = IsBlockCursor();
		if (Engine::EditorField::Field("BlockCursor", _isBlock)) SetBlockCursor(_isBlock);
		Engine::EditorField::Tooltip("立てると、手前に居る間は裏の UI へカーソルが届かない(窓の裏のボタンを押させない)。入れ物・見出しは切っておく");

		UIBase::DrawInspector(a_context);
	}
}
