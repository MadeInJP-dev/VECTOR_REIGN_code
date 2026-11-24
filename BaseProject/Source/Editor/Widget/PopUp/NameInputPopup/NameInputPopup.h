#pragma once
#include "Editor/Widget/PopUp/Popup.h"

namespace Editor
{
	/// <summary>
	/// 名前を1つ打って決めるモーダル
	///
	/// 「名前を付けて保存」「新しく作る」のように、名前の欄・決定・やめるだけの窓の共通部品。
	///
	/// ・開いた瞬間に欄へフォーカスが入る。Enter でも決定できる
	/// ・名前が空のあいだは決定を押せない
	/// ・決定の処理が false を返したら閉じない(同名がある等。理由はログか説明欄に出す)
	/// </summary>
	class NameInputPopup
	{
	public:

		// a_name         : ポップアップの名前(見出し)
		// a_fieldLabel   : 欄のラベル
		// a_confirmLabel : 決定ボタンの文字
		NameInputPopup(const std::string& a_name, const std::string& a_fieldLabel, const std::string& a_confirmLabel);
		~NameInputPopup() = default;
		NON_COPYABLE_NON_MOVABLE(NameInputPopup);

		/// <summary>決定したときの処理。true を返すと閉じる</summary>
		void SetOnConfirm(const std::function<bool(const std::string&)>& a_func) { m_onConfirm = a_func; }

		/// <summary>欄の下に出す説明を、入力中の名前から作る(保存先など)。空を返せば出さない</summary>
		void SetHint(const std::function<std::string(const std::string&)>& a_func) { m_hint = a_func; }

		/// <summary>開く要求。a_initialName が欄の初期値になる</summary>
		void Open(const std::string& a_initialName = "");

		/// <summary>描画</summary>
		void Draw();

	private:

		// 中身
		void DrawContent();

	private:

		Popup m_popup;
		std::string m_fieldLabel;
		std::string m_confirmLabel;
		std::string m_input;			// 入力中の名前

		std::function<bool(const std::string&)> m_onConfirm;
		std::function<std::string(const std::string&)> m_hint;
	};
}
