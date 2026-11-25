#include "InputGuide.h"

#include "Engine/ECS/Schedule/SystemContext.h"	// ObjectContext が運ぶサービス群
#include "Engine/ECS/World/World.h"
#include "Engine/EditorField/EditorField.h"
#include "Engine/GameObject/ObjectManager/ObjectManager.h"
#include "Engine/Input/InputManager/InputManager.h"

#include "Application/Object/Core/ObjectPicker.h"
#include "Application/Object/UI/Core/UIBase.h"
#include "Application/WorldResource/UserDataResource.h"	// 操作説明を出すか(プレイヤーの設定)
#include "Application/Game/UserData/UserData.h"

namespace App::Object
{
	//======================================================================================
	// 更新 : 設定 → 切り替えのアクション → 最初の時間 の順に見て、板と札の出し入れを決める
	//======================================================================================
	void InputGuide::Update(Engine::GameObject::ObjectContext& a_context)
	{
		if (!a_context.pObjectManager) return;

		// エディターで配置を見ている間は板を出しっぱなしにする(時間も進めない)
		if (m_isPreview)
		{
			ApplyVisible(a_context, true, true);
			return;
		}

		// ユーザー設定で切られている : 板も札も出さない(最初の時間も進めない)
		if (!IsEnabledByUserSetting(a_context))
		{
			ApplyVisible(a_context, false, false);
			return;
		}

		// 切り替えのアクション : 押すたびに入れ替える。最初の時間の途中でも、押したらそこで終わる
		auto* _pInputManager = (a_context.pServices) ? a_context.pServices->pInputManager : nullptr;
		const bool _isInputEnable = _pInputManager && _pInputManager->IsGameInputEnable();
		if (_isInputEnable && _pInputManager->IsPress(m_toggleAction))
		{
			SetVisible(!m_isVisible);
		}
		else if (m_isIntro)
		{
			// 最初の時間 : 過ぎたら隠して、以後は切り替えだけで出し入れする
			m_elapsedTime += a_context.dt;
			if (m_elapsedTime >= m_visibleTime)
			{
				SetVisible(false);
			}
		}

		// 板を隠している間だけ札を出す
		ApplyVisible(a_context, m_isVisible, !m_isVisible);
	}

	void InputGuide::SetVisible(bool a_isVisible)
	{
		m_isVisible = a_isVisible;
		m_isIntro = false;
	}

	bool InputGuide::IsEnabledByUserSetting(Engine::GameObject::ObjectContext& a_context)
	{
		const auto* _pUserDataResource = WorldResource::UserDataResource::Find(a_context.pWorld);
		if (!_pUserDataResource || !_pUserDataResource->pUserData) return true;

		return _pUserDataResource->pUserData->GetGameSettings().isControlGuideVisible;
	}

	void InputGuide::ApplyVisible(Engine::GameObject::ObjectContext& a_context, bool a_isPanelShown, bool a_isHintShown) const
	{
		// 同じ値を書くと出し入れの演出が流れ直すことがあるので、変わるときだけ書く
		const auto _apply = [&a_context](const Core::GUID& a_guid, bool a_isShown)
			{
				auto* _pUI = Picker::Find<UIBase>(a_context.pObjectManager, a_guid);
				if (_pUI && _pUI->IsVisible() != a_isShown) _pUI->SetVisible(a_isShown);
			};

		_apply(m_inputGuidPanel, a_isPanelShown);
		_apply(m_closePanel, a_isHintShown);
	}

	//======================================================================================
	// アーカイブ
	//======================================================================================
	void InputGuide::Archive(Engine::Persistence::Archive& a_ar, Engine::GameObject::ObjectContext& /*a_context*/)
	{
		a_ar.GUIDField("PanelGUID", m_inputGuidPanel);
		a_ar.GUIDField("HintGUID", m_closePanel);
		a_ar.Field("VisibleTime", m_visibleTime);
		Game::ActionField(a_ar, "ToggleActionName", m_toggleAction);
	}

	//======================================================================================
	// インスペクター
	//======================================================================================
	void InputGuide::DrawInspector(Engine::GameObject::ObjectContext& a_context)
	{
		auto* _pObjectManager = a_context.pObjectManager;

		Engine::EditorField::Header("InputGuide");
		Engine::EditorField::HelpText("最初は VisibleTime 秒だけ板を出し、その後は ToggleAction で板と札を入れ替える。ユーザー設定の「操作説明」が切られていたら両方隠す");

		Picker::DrawCombo<UIBase>("Panel", _pObjectManager, m_inputGuidPanel);
		Engine::EditorField::Tooltip("操作説明の板(UI)。行は子に置く。キーボードとコントローラーの出し分けは各 UI のコントローラー用の飾りで行う");

		Picker::DrawCombo<UIBase>("Hint", _pObjectManager, m_closePanel);
		Engine::EditorField::Tooltip("板を隠している間に出す札(「TAB 操作説明」など)");

		Engine::EditorField::Field("VisibleTime", m_visibleTime, 0.1f, 0.0f, 600.0f, "%.1f sec");
		Engine::EditorField::Tooltip("最初に板を出しておく時間(秒)。過ぎたら隠し、以後は時間で消えない");

		Engine::EditorField::Field("ToggleAction", m_toggleAction);
		Engine::EditorField::Tooltip("押すたびに板と札を入れ替えるアクション(既定 : InputGuide = Tab / Back ボタン)");

		Engine::EditorField::Field("Preview", m_isPreview);
		Engine::EditorField::Tooltip("配置を見るために板と札を両方出しておく(保存はされない)");

		Engine::EditorField::Value("Mode", "%s", m_isVisible ? "visible" : "hidden");
		Engine::EditorField::Value("Intro", "%s (%.1f / %.1f sec)", m_isIntro ? "yes" : "no", m_elapsedTime, m_visibleTime);
	}
}
