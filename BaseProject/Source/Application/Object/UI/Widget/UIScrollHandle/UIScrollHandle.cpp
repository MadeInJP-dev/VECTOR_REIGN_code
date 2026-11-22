#include "UIScrollHandle.h"

#include "Engine/EditorField/EditorField.h"

namespace App::Object
{
	//======================================================================================
	// インスペクター
	//======================================================================================
	void UIScrollHandle::DrawInspector(Engine::GameObject::ObjectContext& a_context)
	{
		Engine::EditorField::Header("ScrollHandle");
		Engine::EditorField::HelpText("押している間を知らせるだけ。値を動かすのは、この UI を指しているスクロールバー側");

		UISelectable::DrawInspector(a_context);
	}
}
