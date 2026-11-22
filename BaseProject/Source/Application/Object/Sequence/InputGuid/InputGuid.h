#pragma once

#include "Engine/GameObject/BaseObject/BaseObject.h"
#include "Application/Game/Core/InputSettings.h"

namespace App::Object
{
	//==========================================================================================
	// 戦闘中の操作説明(画面左下の板)
	//
	// 見た目(板・キーの札・「ミサイル発射」などの文字)はシーンに置いた UI が持つ。
	// キーボードとコントローラーの表示の出し分けは、各 UI のコントローラー用の飾り(GamepadDecoration)が行う。
	// ここが持つのは、板と「TAB 操作説明」の札をいつ出すかだけ。
	//
	//   Panel … 操作説明の板(UI)。行は子に置く(親が隠れると子も隠れる)
	//   Hint  … 板を隠している間に出す札(UI)。「TAB で出せる」ことを知らせる
	//
	// ・ユーザー設定の「操作説明」(GameSettings::isControlGuideVisible)が切られている間は、板も札も出さない。
	// ・入っているときは、最初は VisibleTime 秒だけ板を出し、過ぎたら隠して札を出す。
	// ・その後は切り替えのアクション(既定 : Tab / Back ボタン)を押すたびに板と札を入れ替える。
	//   一度切り替えたら時間では消えない(最初の時間内に押しても同じ)。
	//==========================================================================================
	class InputGuid final : public Engine::GameObject::BaseObject
	{
	public:

		/// <summary>
		/// 更新処理 : 設定・時間・切り替えのアクションから、板と札の出し入れを決める
		/// </summary>
		/// <param name="a_context">オブジェクトに配られるサービス</param>
		void Update(Engine::GameObject::ObjectContext& a_context) override;

		/// <summary>
		/// アーカイブ処理
		/// </summary>
		/// <param name="a_ar">読み書きするアーカイブ</param>
		/// <param name="a_context">オブジェクトに配られるサービス</param>
		void Archive(Engine::Persistence::Archive& a_ar, Engine::GameObject::ObjectContext& a_context) override;

		//=======================================================================
		// 表示モード
		//=======================================================================

		/// <summary>
		/// 板を出す表示モードか
		/// </summary>
		/// <remarks>ユーザー設定で切られていると、表示モードでも板は出ない</remarks>
		bool IsVisible() const override { return m_isVisible; }

		/// <summary>
		/// 表示モードを入れる。最初の時間による表示は終わり、以後は時間で消えない
		/// </summary>
		/// <param name="a_isVisible">板を出すか</param>
		void SetVisible(bool a_isVisible) override;

		//=======================================================================
		// エディター用
		//=======================================================================

		/// <summary>
		/// ヒエラルキー/インスペクターの表示名
		/// </summary>
		const char* GetEditorName() const override { return "InputGuid"; }

		/// <summary>
		/// インスペクター
		/// </summary>
		/// <param name="a_context">オブジェクトに配られるサービス</param>
		void DrawInspector(Engine::GameObject::ObjectContext& a_context) override;

	private:

		/// <summary>
		/// ユーザー設定で操作説明が入っているか
		/// </summary>
		/// <remarks>設定を引けないワールド(エディターの確認用など)では入っている扱い</remarks>
		static bool IsEnabledByUserSetting(Engine::GameObject::ObjectContext& a_context);

		/// <summary>
		/// 板と札の出し入れを入れる(今と同じなら書かない)
		/// </summary>
		/// <param name="a_context">オブジェクトに配られるサービス</param>
		/// <param name="a_isPanelShown">板を出すか</param>
		/// <param name="a_isHintShown">札を出すか</param>
		void ApplyVisible(Engine::GameObject::ObjectContext& a_context, bool a_isPanelShown, bool a_isHintShown) const;

	private:

		//------------------------------------------------------------------------------
		// 設定(保存される)
		//------------------------------------------------------------------------------
		Core::GUID m_inputGuidPanel = {};		// 操作説明の板。行は子に置く
		Core::GUID m_closePanel = {};			// 板を隠している間に出す札(「TAB 操作説明」)
		float m_visibleTime = 10.0f;			// 最初に板を出しておく時間(秒)。過ぎたら隠す
		Game::EGameAction m_toggleAction = Game::EGameAction::InputGuid;	// 押すたびに板と札を入れ替えるアクション

		//------------------------------------------------------------------------------
		// 状態(保存しない)
		//------------------------------------------------------------------------------
		bool m_isVisible = true;		// 表示モード(板を出すか) : 最初は出す
		bool m_isIntro = true;			// 最初の時間による表示の途中か。切り替えたか時間が過ぎたら終わる
		float m_elapsedTime = 0.0f;		// 最初の表示を始めてからの時間(秒)
		bool m_isPreview = false;		// エディターで配置を見るために板を出しておくか
	};
}
