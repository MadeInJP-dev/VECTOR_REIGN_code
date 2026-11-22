#include "PauseSequence.h"

#include "Engine/ECS/Schedule/SystemContext.h"	// ObjectContext が運ぶサービス群
#include "Engine/GameObject/ObjectManager/ObjectManager.h"
#include "Engine/Input/InputManager/InputManager.h"
#include "Engine/Scene/SceneManager/SceneManager.h"
#include "Engine/EditorField/EditorField.h"

#include "Application/Object/UI/Core/UIBase.h"
#include "Application/Object/UI/Widget/UIButton/UIButton.h"

//==========================================================================================
// PauseSequence
//
// ポーズ画面で「閉じる」「やめて別のシーンへ移る」だけを持つ。
//
// ポーズ画面はゲームのシーンへ重ねて出している(Push)ので、閉じる(Pop)と後ろの
// ゲームがそのまま続きから動き出す。敵の配置もウェーブの進行も残ったままになる。
//
// ・重ねるのはゲーム側(SceneSequence)、閉じるのはここ
//     どちらも同じ入力(Pause)を見るが、更新されるのは一番上のシーンだけなので、
//     開いている間はここ、閉じている間はあちら、と自然に分かれる。
//
// ・やめるときは先に閉じる
//     重ねたままシーンを差し替えると、入れ替わるのは後ろのゲームの方で、
//     ポーズ画面が乗りっぱなしになる。Pop してから Replace を積む。
//     切り替え命令は積んだ順に処理されるので、この2つは同じフレームで片付く。
//==========================================================================================
namespace App::Object
{
	void PauseSequence::Update(Engine::GameObject::ObjectContext& a_context)
	{
		//==============================================================
		// カーソルの固定を切る
		//--------------------------------------------------------------
		// プレイ中は視点操作のためにカーソルを毎フレーム画面中央へ戻している。
		// そのままではカーソルを動かせず、中央のボタン以外を狙えない
		//==============================================================
		if (m_isReleaseCursorLock && a_context.pServices && a_context.pServices->pInputManager)
		{
			if (a_context.pServices->pInputManager->IsCursorLockActive())
			{
				a_context.pServices->pInputManager->SetCursorCentered(false);
			}
		}

		// ボタンへの差し込みと、戻る(開いたのと同じキーで閉じる)
		SequenceBase::Update(a_context);

		//==============================================================
		// BGM
		//--------------------------------------------------------------
		// 自分のBGMは絞りの対象から外す。対象のままだと自分で自分を小さくする。
		// 下のゲームBGMは重ねている間ずっと絞っておく : 毎フレーム入れているのは、
		// 別の誰かが戻してしまっても押し切れるようにするため
		//==============================================================
		m_bgm.SetDuckTarget(false);
		SequenceBgm::SetGlobalDuck(m_gameBgmDuck);

		m_bgm.Update(a_context);

		// 下のゲームの HUD を隠す(閉じるときに戻す)
		if (m_isHideGameHUD) UIBase::SetHUDSuppressed(true);
	}

	//======================================================================================
	// ボタンへ押下時の処理を差し込む
	//--------------------------------------------------------------------------------------
	// ・再開 : 自分を外すだけ(後ろのゲームは続きから動き出す)
	// ・やめる : 下のゲームまで全部外して行き先へ。ポーズ画面を出したまま染めてから切り替わるので、
	//           先に自分だけ外したとき(ポーズが消えて HUD が戻ってから暗くなる)のちらつきが出ない
	// ・設定 : ポーズは閉じずに上へ重ねる。設定画面が自分を外せばポーズの続きへ戻る
	//
	// 開いたのと同じキーで閉じるのは OnBack。開いたフレームの押下はゲーム側が受け取っており、
	// こちらが動き出す次のフレームには押しっぱなし(Hold)になっているので、開いた勢いで閉じることはない
	//======================================================================================
	void PauseSequence::BindButtons(Engine::GameObject::ObjectContext& a_context)
	{
		using Engine::Scene::ESceneChangeType;

		BindButton(a_context, m_resumeButtonGUID, "ResumeButton",
			[this]() { ReserveResume(RefContext()); });
		BindButton(a_context, m_exitButtonGUID, "ExitButton",
			[this]() { ReserveScene(RefContext(), m_exitSceneGUID, ESceneChangeType::ReplaceAll, "Exit"); });
		BindButton(a_context, m_optionButtonGUID, "OptionButton",
			[this]() { ReserveScene(RefContext(), m_optionSceneGUID, ESceneChangeType::Push, "Option"); });
	}

	void PauseSequence::ReserveResume(Engine::GameObject::ObjectContext& a_context)
	{
		ReserveScene(a_context, Core::DEFAULT_GUID, Engine::Scene::ESceneChangeType::Pop, "Resume");
	}

	//======================================================================================
	// 解放 : カーソルの固定を設定値へ戻す
	//======================================================================================
	void PauseSequence::Release(Engine::GameObject::ObjectContext& a_context)
	{
		// 借りているBGMを返す
		m_bgm.Release(a_context);

		// 絞ったぶんを戻す。戻し忘れると、ゲームへ帰った後も小さいままになる
		SequenceBgm::SetGlobalDuck(1.0f);

		// 隠した HUD も戻す
		if (m_isHideGameHUD) UIBase::SetHUDSuppressed(false);

		if (!m_isReleaseCursorLock) return;
		if (!a_context.pServices) return;
		if (!a_context.pServices->pInputManager) return;

		// ポーズで切ったぶんを戻す。切りっぱなしにすると、
		// 戻った先で視点操作のカーソル固定が効かなくなる
		const bool _isLocked =
			a_context.pServices->pInputManager->GetConfig().isCursorLockedToCenter;

		a_context.pServices->pInputManager->SetCursorCentered(_isLocked);
	}

	//======================================================================================
	// シリアライズ
	//======================================================================================
	void PauseSequence::Archive(Engine::Persistence::Archive& a_ar, Engine::GameObject::ObjectContext& /*a_context*/)
	{
		a_ar.GUIDField("ResumeButtonGUID", m_resumeButtonGUID);
		a_ar.GUIDField("ExitButtonGUID", m_exitButtonGUID);
		a_ar.GUIDField("ExitSceneGUID", m_exitSceneGUID);
		Game::ActionField(a_ar, "PauseActionName", m_pauseAction);
		a_ar.Field("IsReleaseCursorLock", m_isReleaseCursorLock);
		a_ar.Field("GameBgmDuck", m_gameBgmDuck);

		m_bgm.Archive(a_ar);

		// ---- ここから下は後から足したもの : 追加は必ず末尾へ ----
		// 区切りを持たない古い .ob* には無いので読まない
		if (!a_ar.IsLegacyLayout())
		{
			a_ar.GUIDField("OptionButtonGUID", m_optionButtonGUID);
			a_ar.GUIDField("OptionSceneGUID", m_optionSceneGUID);
			a_ar.Field("IsHideGameHUD", m_isHideGameHUD);
		}
	}

	//======================================================================================
	// インスペクター
	//======================================================================================
	void PauseSequence::DrawInspector(Engine::GameObject::ObjectContext& a_context)
	{
		Engine::EditorField::Header("Buttons");

		// 同じシーンに置いた UIButton から選ぶ
		auto _drawButtonCombo = [&](const char* a_label, Core::GUID& a_inoutGUID)
			{
				std::string _current = a_inoutGUID.IsValid() ? a_inoutGUID.String() : "None";

				Engine::EditorField::ComboScope _combo(a_label, _current.c_str());
				if (!_combo) return;

				if (Engine::EditorField::Selectable("None", !a_inoutGUID.IsValid()))
				{
					a_inoutGUID = {};
					RequestRebind();
				}

				if (a_context.pObjectManager)
				{
					const auto& _objectVec = a_context.pObjectManager->GetObjects();
					for (size_t _i = 0; _i < _objectVec.size(); ++_i)
					{
						auto* _pButton = Core::TypeInfo::Cast<UIButton>(_objectVec[_i]);
						if (!_pButton) continue;

						// 同名でもIDがぶつからないようにする
						Engine::EditorField::IDScope _id(static_cast<int>(_i));

						const bool _isSelected = (a_inoutGUID == _pButton->GetGUID());
						if (Engine::EditorField::Selectable(_pButton->GetGUID().String().c_str(), _isSelected))
						{
							a_inoutGUID = _pButton->GetGUID();

							// 差し込み直させる
							RequestRebind();
						}
						if (_isSelected) Engine::EditorField::SetItemDefaultFocus();
					}
				}
			};

		_drawButtonCombo("Resume", m_resumeButtonGUID);
		_drawButtonCombo("Exit", m_exitButtonGUID);
		_drawButtonCombo("Option", m_optionButtonGUID);

		Engine::EditorField::Header("Option Scene");

		Engine::EditorField::AssetField(*a_context.pServices, "OptionScene", Engine::Resource::EAssetType::Scene, m_optionSceneGUID);
		Engine::EditorField::Tooltip("Option を押したときに重ねる設定画面のシーン");
		if (!m_optionSceneGUID.IsValid())
		{
			Engine::EditorField::HelpText("(未設定 : Option を押しても開きません)");
		}

		Engine::EditorField::Header("Exit Scene");

		Engine::EditorField::AssetField(*a_context.pServices, "Scene", Engine::Resource::EAssetType::Scene, m_exitSceneGUID);
		Engine::EditorField::Tooltip("やめたときの行き先(ホームなど)");
		if (!m_exitSceneGUID.IsValid())
		{
			Engine::EditorField::HelpText("(未設定 : Exit を押しても移りません)");
		}

		Engine::EditorField::Header("Input");

		Engine::EditorField::Field("Pause Action", m_pauseAction);
		Engine::EditorField::Tooltip("これを押しても閉じる。開くのと同じ名前にしておく");

		m_bgm.DrawInspector(a_context);

		Engine::EditorField::Field("GameBgmDuck", m_gameBgmDuck, 0.01f, 0.0f, 1.0f);
		Engine::EditorField::Tooltip("ポーズ中、下のゲームBGMへ掛ける倍率(1で絞らない)");

		Engine::EditorField::Field("Hide Game HUD", m_isHideGameHUD);
		Engine::EditorField::Tooltip("ポーズ中、下のゲームの HUD を隠す");

		Engine::EditorField::Header("Cursor");

		Engine::EditorField::Field("ReleaseCursorLock", m_isReleaseCursorLock);
		Engine::EditorField::Tooltip("ポーズの間はカーソルの中央固定を切る");

		// 実行中の状態は表示のみ
		Engine::EditorField::Header("Runtime");
		Engine::EditorField::Value("Bound", "%s", IsBound() ? "yes" : "no");
		Engine::EditorField::Value("Leaving", "%s", IsLeaving() ? "yes" : "no");
	}
}
