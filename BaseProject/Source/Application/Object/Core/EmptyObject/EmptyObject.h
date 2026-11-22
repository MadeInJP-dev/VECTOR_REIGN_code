#pragma once

#include "Engine/GameObject/Objects/SpriteObject/SpriteObject.h"

namespace App::Object
{
	//======================================================================================
	// 2D の空のオブジェクト : 見た目を持たず、下に置いたものをまとめるフォルダ
	//
	// UI や 2D のオブジェクトを子として下に置き、まとめて動かす・隠すための入れ物。
	// 自分では何も描かず、カーソルにも当たらない。
	//
	// ・子は自分の行列(位置・回転・倍率・Z順)に追従する。位置を (0,0)・倍率 1・回転 0 のままにしておけば、
	//   子の置き場所の値は画面の座標と同じになる(まとめるだけで、子の値を変えずに済む)。
	// ・Visible を切ると、下にあるものは自分の Visible に関係なく描かれず、押せなくなる
	//   (UIBase は親の IsVisible を根まで見る)。
	// ・色と大きさ・ピボットは子へ伝わらないので、編集欄には出さない(保存の形は SpriteObject にそろえてある)
	//======================================================================================
	class EmptyObject2D final : public Engine::GameObject::SpriteObject
	{
	public:

		/// <inheritdoc/>
		const char* GetEditorName() const override { return "EmptyObject2D"; }

		/// <inheritdoc/>
		/// <remarks>区切り "EmptyObject2D" の中に、表示と置き場所(SpriteObject::ArchiveSprite)を並べる</remarks>
		void Archive(Engine::Persistence::Archive& a_ar, Engine::GameObject::ObjectContext& a_context) override;

		/// <summary>
		/// 表示と、子へ伝わる置き場所(位置・回転・倍率・Z順)の編集欄を出す
		/// </summary>
		void DrawInspector(Engine::GameObject::ObjectContext& a_context) override;

		//-----------------------------------------------------------------------
		// 表示の切り替え
		//-----------------------------------------------------------------------

		/// <summary>表示するか(自分の指定)</summary>
		/// <returns>切っていれば、下にあるものも出ない</returns>
		bool IsVisible() const override { return m_isVisible; }

		/// <summary>表示を切り替える</summary>
		/// <param name="a_isVisible">false で下にあるものをまとめて隠す</param>
		/// <remarks>進行役が GUID で束ねて出し入れするときもここを通る(BaseObject::SetVisible)</remarks>
		void SetVisible(bool a_isVisible) override { m_isVisible = a_isVisible; }

	private:

		// 表示するか(保存される)
		bool m_isVisible = true;
	};
}
