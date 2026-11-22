#include "TitleSequence.h"

#include "Engine/ECS/Schedule/SystemContext.h"	// ObjectContext が運ぶサービス群
#include "Engine/GameObject/ObjectManager/ObjectManager.h"
#include "Engine/Input/InputManager/InputManager.h"
#include "Engine/Scene/SceneManager/SceneManager.h"
#include "Engine/MainEngine.h"
#include "Engine/EditorField/EditorField.h"

#include "Application/Object/ObjectPicker.h"
#include "Application/Object/UI/Widget/UIButton/UIButton.h"

//==========================================================================================
// TitleSequence
//
// タイトル画面で「ボタンが押されたらシーンを切り替える」ところだけを持つ。
//
// UIButton は押されたことを知らせるだけの部品にしてあるので、押されて何をするかは
// 使う側が差し込む。ここがその差し込み役で、ボタン自体にはシーンの知識を持たせない。
// リザルトやポーズも、同じ形で別のオブジェクトを用意すればよい。
//
// ・ボタンは GUID で引く
//     ポインタを持つとシーンの読み込み順に縛られるうえ、保存もできない。
//     ObjectManager::FindByGUID なら保存した参照をそのまま解決できる。
// ・カーソルの中央固定を切る
//     プレイ中は視点操作のためにカーソルを毎フレーム画面中央へ戻している。
//     そのままではカーソルを動かせず、中央のボタン以外を狙えない。
//     タイトルの間だけ切って、抜けるときに設定値へ戻す。
//==========================================================================================
namespace App::Object
{
	void TitleSequence::Update(Engine::GameObject::ObjectContext& a_context)
	{
		//==============================================================
		// カーソルの固定を切る
		//--------------------------------------------------------------
		// 毎フレーム呼んでいるのは、他所で固定を入れ直されても
		// タイトルの間は必ず解除された状態にしたいため
		//==============================================================
		if (m_isReleaseCursorLock && a_context.pServices && a_context.pServices->pInputManager)
		{
			if (a_context.pServices->pInputManager->IsCursorLockActive())
			{
				a_context.pServices->pInputManager->SetCursorCentered(false);
			}
		}

		// ボタンへの差し込み(最初の更新で1回だけ)
		SequenceBase::Update(a_context);

		// BGM : 初回で鳴らし始め、フェードを進める
		m_bgm.Update(a_context);
	}

	//======================================================================================
	// ボタンへ押下時の処理を差し込む
	//--------------------------------------------------------------------------------------
	// ・はじめる : 遷移先のシーンへ切り替える
	// ・設定     : タイトルは閉じずに上へ重ねる。設定画面が自分を外せばタイトルの続きへ戻る
	// ・終了     : 起動モードによらずアプリを閉じる
	//======================================================================================
	void TitleSequence::BindButtons(Engine::GameObject::ObjectContext& a_context)
	{
		using Engine::Scene::ESceneChangeType;

		BindButton(a_context, m_playButtonGUID, "PlayButton",
			[this]() { ReserveScene(RefContext(), m_nextSceneGUID, ESceneChangeType::Replace, "Next"); });
		BindButton(a_context, m_optionButtonGUID, "OptionButton",
			[this]() { ReserveScene(RefContext(), m_optionSceneGUID, ESceneChangeType::Push, "Option"); });
		BindButton(a_context, m_quitButtonGUID, "QuitButton",
			[this]() { ReserveQuitGame(RefContext()); });
	}

	//======================================================================================
	// 解放 : カーソルの固定を設定値へ戻す
	//======================================================================================
	void TitleSequence::Release(Engine::GameObject::ObjectContext& a_context)
	{
		// 借りているBGMを返す
		m_bgm.Release(a_context);

		if (!m_isReleaseCursorLock) return;
		if (!a_context.pServices) return;
		if (!a_context.pServices->pInputManager) return;

		// タイトルで切ったぶんを戻す。切りっぱなしにすると、
		// 遷移先で視点操作のカーソル固定が効かなくなる
		const bool _isLocked =
			a_context.pServices->pInputManager->GetConfig().isCursorLockedToCenter;

		a_context.pServices->pInputManager->SetCursorCentered(_isLocked);
	}

	//======================================================================================
	// シリアライズ
	//======================================================================================
	void TitleSequence::Archive(Engine::Persistence::Archive& a_ar, Engine::GameObject::ObjectContext& /*a_context*/)
	{
		a_ar.GUIDField("PlayButtonGUID", m_playButtonGUID);
		a_ar.GUIDField("NextSceneGUID", m_nextSceneGUID);
		a_ar.Field("IsReleaseCursorLock", m_isReleaseCursorLock);

		m_bgm.Archive(a_ar);

		// ---- ここから下は後から足したもの : 追加は必ず末尾へ ----
		// 区切りを持たない古い .ob* には無いので読まない
		if (!a_ar.IsLegacyLayout())
		{
			a_ar.GUIDField("OptionButtonGUID", m_optionButtonGUID);
			a_ar.GUIDField("OptionSceneGUID", m_optionSceneGUID);
			a_ar.GUIDField("QuitButtonGUID", m_quitButtonGUID);
		}
	}

	//======================================================================================
	// インスペクター
	//======================================================================================
	void TitleSequence::DrawInspector(Engine::GameObject::ObjectContext& a_context)
	{
		Engine::EditorField::Header("Play Button");

		// 同じシーンに置いた UIButton から選ぶ
		std::string _current = "None";
		if (m_playButtonGUID.IsValid()) _current = m_playButtonGUID.String();

		if (Engine::EditorField::ComboScope _combo{ "Button", _current.c_str() })
		{
			if (Engine::EditorField::Selectable("None", !m_playButtonGUID.IsValid()))
			{
				m_playButtonGUID = {};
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

					const bool _isSelected = (m_playButtonGUID == _pButton->GetGUID());
					if (Engine::EditorField::Selectable(_pButton->GetGUID().String().c_str(), _isSelected))
					{
						m_playButtonGUID = _pButton->GetGUID();

						// 差し込み直させる
						RequestRebind();
					}
					if (_isSelected) Engine::EditorField::SetItemDefaultFocus();
				}
			}
		}

		Engine::EditorField::Header("Next Scene");

		Engine::EditorField::AssetField(*a_context.pServices, "Scene", Engine::Resource::EAssetType::Scene, m_nextSceneGUID);

		Engine::EditorField::Header("Option / Quit");

		if (Picker::DrawCombo<UIButton>("Option", a_context.pObjectManager, m_optionButtonGUID)) RequestRebind();
		Engine::EditorField::AssetField(*a_context.pServices, "OptionScene", Engine::Resource::EAssetType::Scene, m_optionSceneGUID);
		Engine::EditorField::Tooltip("Option を押したときに重ねる設定画面のシーン");
		if (Picker::DrawCombo<UIButton>("Quit", a_context.pObjectManager, m_quitButtonGUID)) RequestRebind();
		Engine::EditorField::Tooltip("押したらアプリを閉じるボタン");

		m_bgm.DrawInspector(a_context);

		Engine::EditorField::Header("Cursor");

		Engine::EditorField::Field("ReleaseCursorLock", m_isReleaseCursorLock);
		Engine::EditorField::Tooltip("タイトルの間はカーソルの中央固定を切る");

		// 実行中の状態は表示のみ
		Engine::EditorField::Header("Runtime");
		Engine::EditorField::Value("Bound", "%s", IsBound() ? "yes" : "no");
		Engine::EditorField::Value("Leaving", "%s", IsLeaving() ? "yes" : "no");
	}
}
