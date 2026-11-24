#pragma once

#include "Engine/GameObject/BaseObject/BaseObject.h"

namespace App::Object
{
	class UISelectable;

	//===========================================================================
	// UIグループ : キー・パッドで UI を順に選ぶ(項目移動)
	//
	// 各 UI が持つ「前・次の UI」(UISelectable::GetNavPrevGUID / GetNavNextGUID)をたどって、
	// 選んでいる UI を移す。左右は「左・右の UI」(GetNavLeftGUID / GetNavRightGUID)へ移り、
	// 指していなければ前・次と同じ。つながりは UI 側が持つので、ここが保存するのは最初の UI だけ。
	// 今どれを選んでいるかは実行中だけ覚える(保存しない)。
	//
	//   RB(NextItem。キーボードは割り当て無し)          … 次へ
	//   LB(PrevItem)                                   … 前へ
	//   矢印キー / 左スティック / 十字キー(BottonMove) … 上で前、下で次、左右は Left / Right(空なら前・次)
	//   Enter / A(Decide)                              … 選んでいる UI を押す(押すのは UIInteraction)
	//
	// ・マウスを動かす・クリックするとカーソル操作へ戻り、選択の表示は消える。
	//   カーソル操作の間は、カーソルが乗った UI を「今選んでいるもの」として覚えておき、
	//   次にキーを押したときはそこから動く。切り替えた最初の1回は選択を見せるだけで動かさない。
	// ・選ばれている UI は「乗っている」(IsHovered)と同じ扱いになる。
	//   飾りの Hovered・乗った音・進行役の「乗ったら説明を出す」がそのまま効く。
	// ・選べるのは、出ていて(上の親も含む)触れる(Interactable)押せる UI だけ。
	//   選べないものは飛ばして、その先へ進む。
	// ・選べる UI が1つも無い間(パネルごと隠れているなど)は何もしない。
	//   また出てきたときは最初の UI から選び直す(SetCurrentGUID で決めてあればそちら)。
	// ・同じシーンで複数のグループが同時に出ているときは、Priority の大きい1つだけが動く
	//   (一覧の上に確認の箱を出すときなど)。取り合いは UINavigationResource
	//===========================================================================
	class UINavigationGroup final : public Engine::GameObject::BaseObject
	{
	public:

		/// <summary>
		/// 更新前処理 : 入力を見て選択を移し、選んでいる UI を名乗る
		/// (UI が Update で「選ばれているか」を見るので、それより前に済ませる)
		/// </summary>
		void PreUpdate(Engine::GameObject::ObjectContext& a_context) override;

		/// <summary>アーカイブ</summary>
		void Archive(Engine::Persistence::Archive& a_ar, Engine::GameObject::ObjectContext& a_context) override;

		/// <summary>今選んでいる UI(まだ一度も出ていなければ空)</summary>
		const Core::GUID& GetCurrentGUID() const { return m_currentGUID; }

		/// <summary>
		/// 選ぶ UI を外から決める
		/// </summary>
		/// <remarks>
		/// 進行役が画面を開くときに、最初に選んでおく項目を変えたいとき用。
		/// グループが隠れている間に決めておけば、出てきたときに最初の UI より優先する
		/// </remarks>
		void SetCurrentGUID(const Core::GUID& a_guid);

		//=======================================================================
		// エディター用
		//=======================================================================

		/// <summary>ヒエラルキー/インスペクター表示名</summary>
		const char* GetEditorName() const override { return "UINavigationGroup"; }

		/// <summary>インスペクター</summary>
		void DrawInspector(Engine::GameObject::ObjectContext& a_context) override;

	private:

		// 今選ぶ UI を決め直す
		// 出てきた直後なら最初の UI(外から決めてあればそれ)から。
		// 選んでいた UI が選べなくなっていたら(隠れた・無効にされた)、次へ進めたものにする
		// 戻り値 : 選べる UI が1つも無ければ nullptr
		UISelectable* ResolveCurrent(const Engine::GameObject::ObjectContext& a_context);

		// a_pFrom から a_step の向きへたどって、最初に選べる UI
		// 戻り値 : 一周しても無い・端で途切れたら nullptr(a_pFrom 自身は返さない)
		UISelectable* FindSelectable(const Engine::GameObject::ObjectContext& a_context, const UISelectable* a_pFrom, int a_step) const;

		// a_pFrom の前の UI
		// UI の Prev を使う。空なら最初の UI から Next をたどって、Next が a_pFrom のものを前とみなす
		// (Next だけつないでも上・左で戻れるように)
		UISelectable* FindPrev(const Engine::GameObject::ObjectContext& a_context, const UISelectable* a_pFrom) const;

		// 左右で移る先を探す
		// UI の Left / Right を使う。空なら FindSelectable で前・次へ。
		// 指した先が選べないときは nullptr(動かない)
		UISelectable* FindSideways(const Engine::GameObject::ObjectContext& a_context, const UISelectable* a_pFrom, int a_stepX) const;

		// 最初の UI から前・次・左・右をたどれる中で、カーソルが乗っている UI(無ければ nullptr)
		UISelectable* FindHoveredInChain(const Engine::GameObject::ObjectContext& a_context) const;

		// 選べるか : 押せて、触れて、出ている(上の親も含む)
		static bool IsSelectable(const Engine::GameObject::ObjectContext& a_context, const UISelectable* a_pUI);

		// インスペクター : 最初の UI から Next をたどった並び(つなぎ方の確認用)
		void DrawChainInspector(Engine::GameObject::ObjectContext& a_context);

	private:

		//------------------------------------------------------------------------------
		// 設定(保存される)
		//------------------------------------------------------------------------------
		Core::GUID m_firstGUID = {};	// 最初に選ぶ UI。ここから各 UI の Next をたどる
		int m_priority = 0;				// 同時に出ている他のグループとの優先度(大きいほうが動く)

		//------------------------------------------------------------------------------
		// 状態(保存しない)
		//------------------------------------------------------------------------------
		Core::GUID m_currentGUID = {};		// 今選んでいる UI
		bool m_isCurrentRequested = false;	// 外から選ぶ UI を決められたか(出てきたときに最初の UI より優先する)
		bool m_isAvailable = false;			// 前のフレームに選べる UI があったか(出てきた瞬間を知るため)
		bool m_isFocusShown = false;		// 前のフレームに選択を見せていたか(切り替えた最初の1回は動かさないため)
	};
}
