#pragma once

#include "Application/Object/Sequence/Core/SequenceBase.h"

#include "Application/Object/Sequence/Core/SequenceBgm.h"

namespace App::Object
{
	/// <summary>
	/// タイトル画面の進行役 : シーンに一つ置く
	/// </summary>
	/// <remarks>
	/// UIButton は「押された」ことを知らせるだけで、押されて何をするかは持たない。
	/// その差し込み先をここが引き受ける。
	///
	///   ・シーン上の UIButton を GUID で探し、押されたらシーンを切り替える処理を差し込む
	///     (始める = 切り替え / 設定 = 設定画面を重ねる / 終了 = アプリを閉じる)
	///   ・タイトルの間はカーソルの中央固定を切る(固定したままだとカーソルを動かせない)
	///
	/// ボタンの見た目・位置は UIButton 側、背景は UIElement 側が持つ。
	/// ここが持つのは「どのボタンを押したらどのシーンへ行くか」だけ。
	/// </remarks>
	class TitleSequence : public SequenceBase
	{
	public:

		/// <summary>更新処理 : ボタンへの差し込みと、カーソル固定の解除</summary>
		void Update(Engine::GameObject::ObjectContext& a_context) override;

		/// <summary>解放処理 : カーソル固定を設定値へ戻す</summary>
		void Release(Engine::GameObject::ObjectContext& a_context) override;

		/// <summary>アーカイブ</summary>
		void Archive(Engine::Persistence::Archive& a_ar, Engine::GameObject::ObjectContext& a_context) override;

		//=======================================================================
		// エディター用
		//=======================================================================

		/// <summary>ヒエラルキー/インスペクター表示名</summary>
		const char* GetEditorName() const override { return "TitleSequence"; }

		/// <summary>インスペクター : 対象ボタンと遷移先の設定</summary>
		void DrawInspector(Engine::GameObject::ObjectContext& a_context) override;

	protected:

		// ボタンへ押下時の処理を差し込む(SequenceBase が最初の更新で1回だけ呼ぶ)
		void BindButtons(Engine::GameObject::ObjectContext& a_context) override;

		// タイトルは戻る先が無い
		bool IsBackEnabled() const override { return false; }

	private:

		//-------------------------------------------------------------------
		// 設定(保存される)
		//-------------------------------------------------------------------
		// 押したらシーンを切り替えるボタン(同じシーンに置いた UIButton のGUID)
		Core::GUID m_playButtonGUID = {};

		// 遷移先のシーン
		Core::GUID m_nextSceneGUID = {};

		// 押したら設定画面を重ねるボタンと、そのシーン(後から足したもの。未設定なら使わない)
		Core::GUID m_optionButtonGUID = {};
		Core::GUID m_optionSceneGUID = {};

		// 押したらアプリを閉じるボタン(後から足したもの。未設定なら使わない)
		Core::GUID m_quitButtonGUID = {};

		// タイトルの間はカーソルの中央固定を切るか。
		// 固定したままだとカーソルが毎フレーム中央へ戻され、ボタンを狙えない
		bool m_isReleaseCursorLock = true;

		//-------------------------------------------------------------------
		// BGM
		//-------------------------------------------------------------------
		SequenceBgm m_bgm = {};
	};
}
