#pragma once

#include "Application/Object/UI/Core/UIBase.h"

namespace App::Object
{
	/// <summary>
	/// パネル(画面のまとまり)の根 : 開く・閉じるの単位
	/// </summary>
	/// <remarks>
	/// 下(子)に並べた UI は、この UI の表示に従ってまとめて出入りする(UIBase の親子の決まり)。
	/// 開いている(出ている)パネルは、UIManager が開いた順に積み重ねて持つ。
	///
	/// ・開く・閉じるは表示(Visible)そのもの。SetVisible でも、UIManager::Open / Close でもよい。
	///   どちらから変えても積み重ねへ知らせるので、表示の正本は UI の Visible の1つだけ。
	/// ・モーダル(IsModal)のパネルが一番上に開いている間は、その中(子孫)に無い UI はカーソルを受けず、
	///   項目移動グループも、そのパネルの中の UI を選んでいるものしか動かない(確認の窓・横のメニューなど)。
	///   画面の土台になるパネル(ホームのトップ・ミッションセレクトなど)はモーダルにしない。
	/// ・戻る(UIManager::Back)で閉じるか(IsCloseOnBack)は1つずつ決める。
	///   進行役が自分の状態と合わせて閉じるもの(ガレージの一覧など)は切っておく。
	/// </remarks>
	class UIScreen final : public UIBase
	{
	public:

		/// <summary>
		/// 初期化 : UIManager へ名乗り、出ていれば開いたパネルとして積む
		/// </summary>
		void Awake(Engine::GameObject::ObjectContext& a_context) override;

		/// <summary>
		/// 解放処理 : 積み重ねと UIManager の一覧から外れる
		/// </summary>
		void Release(Engine::GameObject::ObjectContext& a_context) override;

		/// <summary>
		/// 開く・閉じる(表示の切り替え)
		/// </summary>
		/// <remarks>切り替わったときだけ UIManager の積み重ねへ知らせる(開いたら一番上へ、閉じたら外す)</remarks>
		void SetVisible(bool a_isVisible) override;

		/// <summary>アーカイブ</summary>
		void Archive(Engine::Persistence::Archive& a_ar, Engine::GameObject::ObjectContext& a_context) override;

		/// <summary>モーダルか : 一番上に開いている間、中に無い UI へカーソルと項目移動を渡さない</summary>
		bool IsModal() const { return m_isModal; }

		/// <summary>戻る(UIManager::Back)で閉じるか</summary>
		bool IsCloseOnBack() const { return m_isCloseOnBack; }

		//=======================================================================
		// エディター用
		//=======================================================================

		/// <summary>ヒエラルキー/インスペクター表示名</summary>
		const char* GetEditorName() const override { return "UIScreen"; }

		/// <summary>インスペクター</summary>
		void DrawInspector(Engine::GameObject::ObjectContext& a_context) override;

	private:

		// UIManager の積み重ねへ、開いた・閉じたを知らせる(UIManager が無いワールドでは何もしない)
		void NotifyManager(bool a_isOpen);

	private:

		// モーダルか(保存される)
		bool m_isModal = true;

		// 戻るで閉じるか(保存される)
		bool m_isCloseOnBack = true;
	};
}
