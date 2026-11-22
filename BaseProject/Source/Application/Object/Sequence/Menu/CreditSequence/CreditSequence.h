#pragma once

#include "Application/Object/Sequence/Core/SequenceBase.h"

#include "Application/Game/Core/InputSettings.h"	// 戻る・スクロールのキー(アクション)
#include "Application/Object/UI/Widget/VariableMutate/ScrollBar/ScrollBar.h"

namespace App::Object
{
	//======================================================================================
	// クレジット画面の進行役 : クレジットのシーンに一つ置く
	//
	// クレジットはホームの上へ重ねて出す(ホームの左上のメニューから Push)。閉じるのはここ(Pop)。
	//
	// ・中身は、文字を飾りで並べた UI 1枚(Content)。置いた位置が一番上までスクロールしたときの位置。
	//   スクロールしたぶんを UIBase::SetRuntimeOffset で上へずらし(保存しない)、見える範囲で切り抜く。
	// ・自分で読み進める : ホイール・右のスクロールバー(掴む / 溝を押す)・BottonMove(矢印キー / 左スティック)。
	// ・戻る(Back。Esc / 右クリック / B)で閉じる。
	// ・操作の案内は見出しの UI の飾りが持つ(キーボード・マウス用とコントローラー用の組を UI が出し分ける)。
	// ・クレジットの間はカーソルの中央固定を切る(スクロールバーを掴めるように)
	//======================================================================================
	class CreditSequence final : public SequenceBase
	{
	public:

		/// <summary>
		/// 更新 : スクロールと戻るを受け取る
		/// </summary>
		/// <param name="a_context">オブジェクトの文脈</param>
		void Update(Engine::GameObject::ObjectContext& a_context) override;

		/// <summary>
		/// 解放 : ずらしと切り抜きを戻し、カーソルの固定を設定値へ戻す
		/// </summary>
		/// <param name="a_context">オブジェクトの文脈</param>
		void Release(Engine::GameObject::ObjectContext& a_context) override;

		/// <summary>
		/// 保存される設定を読み書きする
		/// </summary>
		/// <param name="a_ar">アーカイブ</param>
		/// <param name="a_context">オブジェクトの文脈</param>
		void Archive(Engine::Persistence::Archive& a_ar, Engine::GameObject::ObjectContext& a_context) override;

		//=======================================================================
		// エディター用
		//=======================================================================

		/// <summary>
		/// エディターでの名前
		/// </summary>
		/// <returns>"CreditSequence"</returns>
		const char* GetEditorName() const override { return "CreditSequence"; }

		/// <summary>
		/// インスペクター : 中身の UI・見える範囲・スクロールバー・入力
		/// </summary>
		/// <param name="a_context">オブジェクトの文脈</param>
		void DrawInspector(Engine::GameObject::ObjectContext& a_context) override;

	protected:

		// 戻る : 自分のシーンを外してホームへ戻る
		void OnBack(Engine::GameObject::ObjectContext& a_context) override { ReserveClose(a_context); }

		// 閉じるキー(保存している値)
		Game::EGameAction GetBackAction() const override { return m_backAction; }

	private:

		/// <summary>
		/// スクロールを受け取る(ホイール・スクロールバー・キー / スティック)
		/// </summary>
		/// <param name="a_context">オブジェクトの文脈</param>
		void UpdateScroll(Engine::GameObject::ObjectContext& a_context);

		/// <summary>
		/// 自分のシーンを外してホームへ戻る(1回だけ)
		/// </summary>
		/// <param name="a_context">オブジェクトの文脈</param>
		void ReserveClose(Engine::GameObject::ObjectContext& a_context);

		/// <summary>
		/// 中身をスクロールした位置へずらし、見える範囲で切り抜く。スクロールバーも置き直す
		/// </summary>
		/// <param name="a_context">オブジェクトの文脈</param>
		void ApplyScroll(Engine::GameObject::ObjectContext& a_context);

		/// <summary>
		/// スクロールできる一番下(px)。中身が見える範囲に収まれば 0
		/// </summary>
		/// <returns>スクロールの上限</returns>
		float GetMaxScroll() const;

		/// <summary>
		/// スクロールした位置を、範囲に収めて入れる
		/// </summary>
		/// <param name="a_scroll">スクロールした長さ(px)</param>
		void SetScroll(float a_scroll);

	private:

		//-------------------------------------------------------------------
		// 設定(保存される)
		//-------------------------------------------------------------------
		Core::GUID m_contentGUID = {};		// 中身の UI(文字を飾りで並べたもの)。置いた位置が一番上の位置
		float m_contentHeight = 1000.0f;	// 中身の高さ(px)。スクロールできる長さはここから見える範囲を引いたもの

		float m_viewTop = 140.0f;			// 見える範囲の上端(画面の Y, px)
		float m_viewBottom = 1010.0f;		// 見える範囲の下端(画面の Y, px)

		ScrollBar m_scrollBar = ScrollBar(EScrollBarAxis::Vertical);	// 右のスクロールバー(溝とつまみはシーンの UI)
		float m_barRight = 1824.0f;			// スクロールバーの右端(画面の X, px)
		float m_barWidth = 19.2f;			// スクロールバーの太さ(px)

		float m_wheelStep = 96.0f;			// ホイール1ノッチで動かす長さ(px)
		float m_keyScrollSpeed = 900.0f;	// キー / スティックを倒しきったときの速さ(px/秒)

		Game::EGameAction m_backAction = Game::EGameAction::Back;			// 閉じるキー
		Game::EGameAction m_scrollAction = Game::EGameAction::BottonMove;	// スクロールの軸(上が正)

		bool m_isReleaseCursorLock = true;	// クレジットの間はカーソルの中央固定を切るか

		//-------------------------------------------------------------------
		// 状態(保存しない)
		//-------------------------------------------------------------------
		float m_scroll = 0.0f;				// スクロールした長さ(px)
	};
}
