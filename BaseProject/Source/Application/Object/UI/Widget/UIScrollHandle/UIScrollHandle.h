#pragma once

#include "Application/Object/UI/Core/UISelectable.h"

namespace App::Object
{
	/// <summary>
	/// 押して引く UI : スクロールバーのつまみ(Thumb)と溝(Track)
	/// </summary>
	/// <remarks>
	/// 自分では値を持たず、押されている(IsPressed)・選ばれている(IsNavFocused)ことを知らせるだけ。
	/// 値を動かすのは、この UI を GUID で指している部品(ScrollBar・NumericMutate・CreditSequence)。
	///
	/// ボタン(UIButton)と分けてあるのは、押し切り(IsClicked)ではなく押している間を使うため。
	/// 見た目と当たる場所は飾りで決める(つまみは反応の飾りで光らせる)
	/// </remarks>
	class UIScrollHandle final : public UISelectable
	{
	public:

		//=======================================================================
		// エディター用
		//=======================================================================

		/// <summary>ヒエラルキー/インスペクター表示名</summary>
		const char* GetEditorName() const override { return "UIScrollHandle"; }

		/// <summary>インスペクター</summary>
		void DrawInspector(Engine::GameObject::ObjectContext& a_context) override;
	};
}
