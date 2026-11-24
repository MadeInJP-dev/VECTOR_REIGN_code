#pragma once

#include "Application/Object/Sequence/Core/SequenceBase.h"

#include "Application/Object/Sequence/Core/SequenceBgm.h"

#include "Application/Game/Core/InputSettings.h"

namespace App::Object
{
	/// <summary>
	/// ポーズ画面の進行役 : ポーズ画面のシーンに一つ置く
	/// </summary>
	/// <remarks>
	/// ポーズ画面はゲームのシーンへ**重ねて**出す(Push)。切り替えではないので
	/// 後ろのシーンは消えず、閉じればそのまま続きから動き出す。
	///
	///   重ねるのは  : ゲーム側の SceneSequence(ポーズ画面のシーンを設定しておく)
	///   閉じるのは  : ここ(Pop)
	///
	/// 更新されるのは一番上のシーンだけなので、重ねている間、後ろのゲームは
	/// 描画だけが続いて止まっている(SceneManager::SetUpdateTopSceneOnly)。
	/// 「止める」ための旗はどこにも要らない。
	///
	/// ・ボタン(UIButton)はシーンへ置いて GUID で引く。押されて何をするかはここが
	///   差し込むので、ボタン側はポーズの知識を持たない(タイトル・ホームと同じ作り)。
	/// ・ポーズ中はカーソルの中央固定を切る(固定したままだとボタンを狙えない)。
	/// ・ゲームをやめて別のシーンへ移るときは、**先にポーズを外してから**差し替える。
	///   重ねたまま差し替えると、入れ替わるのは後ろのゲームの方で、
	///   ポーズ画面が乗りっぱなしになる。
	/// </remarks>
	class PauseSequence : public SequenceBase
	{
	public:

		/// <summary>更新処理 : ボタンへの差し込みと、閉じる入力の受け取り</summary>
		void Update(Engine::GameObject::ObjectContext& a_context) override;

		/// <summary>解放処理 : カーソル固定を設定値へ戻す</summary>
		void Release(Engine::GameObject::ObjectContext& a_context) override;

		/// <summary>アーカイブ</summary>
		void Archive(Engine::Persistence::Archive& a_ar, Engine::GameObject::ObjectContext& a_context) override;

		//=======================================================================
		// エディター用
		//=======================================================================

		/// <summary>ヒエラルキー/インスペクター表示名</summary>
		const char* GetEditorName() const override { return "PauseSequence"; }

		/// <summary>インスペクター : 対象ボタンと行き先の設定</summary>
		void DrawInspector(Engine::GameObject::ObjectContext& a_context) override;

	protected:

		// ボタンへ押下時の処理を差し込む(SequenceBase が最初の更新で1回だけ呼ぶ)
		void BindButtons(Engine::GameObject::ObjectContext& a_context) override;

		// 戻る(開いたのと同じキー) : ポーズを閉じてゲームへ戻る
		void OnBack(Engine::GameObject::ObjectContext& a_context) override { ReserveResume(a_context); }

		// 戻るのキーは、開いたのと同じキー(Pause)
		Game::EGameAction GetBackAction() const override { return m_pauseAction; }

	private:

		// ポーズを閉じてゲームへ戻る(自分を外すだけ。後ろのゲームは続きから動き出す)
		void ReserveResume(Engine::GameObject::ObjectContext& a_context);

	private:

		//-------------------------------------------------------------------
		// 設定(保存される)
		//-------------------------------------------------------------------
		// 押したらゲームへ戻るボタン(同じシーンに置いた UIButton のGUID)
		Core::GUID m_resumeButtonGUID = {};

		// 押したらゲームをやめて別のシーンへ移るボタン(任意)
		Core::GUID m_exitButtonGUID = {};

		// やめたときの行き先(ホームやタイトル)。未設定ならボタンを押しても移らない
		Core::GUID m_exitSceneGUID = {};

		// 押したら設定画面を重ねるボタン(任意)と、設定画面のシーン
		Core::GUID m_optionButtonGUID = {};
		Core::GUID m_optionSceneGUID = {};

		// 閉じるのにも使う入力アクション名。開くのと同じキーにしておく
		Game::EGameAction m_pauseAction = Game::EGameAction::Pose;

		// ポーズの間はカーソルの中央固定を切るか。
		// 固定したままだとカーソルが毎フレーム中央へ戻され、ボタンを狙えない
		bool m_isReleaseCursorLock = true;

		/// <summary>
		/// ポーズ中に下のゲームBGMへ掛ける倍率
		/// </summary>
		/// <remarks>
		/// ポーズ画面はゲームのシーンへ重ねて出るので、下の曲は鳴り続ける。
		/// 絞らないと、ポーズ側のBGMや効果音が埋もれる。
		/// 1.0 にすれば何もしない
		/// </remarks>
		float m_gameBgmDuck = 0.35f;

		// 下のゲームの HUD を隠すか(後から足したもの)。
		// 後ろの画をぼかして見せるとき(シーン設定の Backdrop Blur)、HUD だけくっきり残らないように
		bool m_isHideGameHUD = false;

		//-------------------------------------------------------------------
		// BGM
		//-------------------------------------------------------------------
		SequenceBgm m_bgm = {};
	};
}
