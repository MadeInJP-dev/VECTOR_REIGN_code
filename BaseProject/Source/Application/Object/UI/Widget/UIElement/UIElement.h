#pragma once

#include "Application/Object/UI/Core/UIBase.h"

namespace Engine::GameObject
{
	class ObjectMetaRegistry;
}

namespace App::Object
{
	/// <summary>
	/// 振る舞いを持たない UI : 置いて見せるだけのもの・ほかの UI をまとめる入れ物
	/// </summary>
	/// <remarks>
	/// 見た目(画像・文字・板ポリ)はすべて飾り(Decoration)で決まるので、
	/// 見た目ごとのクラスは持たない。背景・ロゴ・見出し・窓・入れ物はどれもこれで作る。
	/// 押されて何かをするならボタン(UIButton)、値を出すならゲージ(UIGauge)を使う。
	///
	/// ・カーソルを遮るか(BlockCursor)は1つずつの設定。
	///   立てると手前に居る間は裏の UI へカーソルが届かない(開いた窓の裏のボタンを押させない)。
	///   切っておけば、カーソルの取り合いに出ないので下の UI を塞がない(入れ物・見出しなど)。
	///
	/// ・下(子)に置いた UI は、位置・回転・倍率・Z順・表示がこの UI に従う(UIBase の決まり)
	///
	/// 何を別の UI にし、何を飾りにするかは 環境/Docs/UIGuidelines.md
	/// </remarks>
	class UIElement final : public UIBase
	{
	public:

		//=======================================================================
		// カーソルを遮るか(既定は遮らない)
		//
		// 遮るだけで自分は反応しない(乗った・押したの状態を持たない)。
		// 押されて何かをするもの・押して引くもの(ScrollBar のつまみ)は UISelectable の派生を使う
		//=======================================================================
		bool IsBlockCursor() const { return m_isBlockCursor; }
		bool IsCursorBlocker() const override { return m_isBlockCursor; }

		/// <summary>
		/// カーソルを遮るかを切り替える
		/// </summary>
		/// <remarks>遮るなら当たり判定も受ける(当たる場所は飾りのボディで決める)</remarks>
		void SetBlockCursor(bool a_isBlock);

		//=======================================================================
		// オブジェクト
		//=======================================================================

		/// <summary>アーカイブ</summary>
		void Archive(Engine::Persistence::Archive& a_ar, Engine::GameObject::ObjectContext& a_context) override;

		//=======================================================================
		// エディター用
		//=======================================================================

		/// <summary>ヒエラルキー/インスペクター表示名</summary>
		const char* GetEditorName() const override { return "UIElement"; }

		/// <summary>インスペクター</summary>
		void DrawInspector(Engine::GameObject::ObjectContext& a_context) override;

	private:

		// カーソルを遮るか(保存される)
		bool m_isBlockCursor = false;
	};
}
