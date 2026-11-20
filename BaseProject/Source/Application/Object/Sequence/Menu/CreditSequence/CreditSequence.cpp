#include "CreditSequence.h"

#include "Engine/ECS/Schedule/SystemContext.h"	// ObjectContext が運ぶサービス群
#include "Engine/Input/InputManager/InputManager.h"
#include "Engine/Scene/SceneManager/SceneManager.h"
#include "Engine/EditorField/EditorField.h"

#include "Application/Object/ObjectPicker.h"
#include "Application/Object/UI/Core/UIBase.h"

//==========================================================================================
// CreditSequence
//
// 中身を自分で読み進めるスクロールと、戻るで閉じるだけを持つ。中身(何を載せるか・見た目)はシーンの UI の飾りが持つ。
//
// ・重ねるのはホーム(HomeSequence の CREDIT)、閉じるのはここ(Pop)
//     更新されるのは一番上のシーンだけなので、重ねている間ホームは止まっている。
//     Pop すればホームの続きへ戻る(設定画面と同じ)。
// ・スクロールの作りは設定画面のパネル(ScrollPanelBase)と同じ : 位置は 0〜上限の長さで持ち、
//   スクロールバーとは 0〜1 の割合でやり取りする。
//==========================================================================================
namespace App::Object
{
	//======================================================================================
	// 更新
	//======================================================================================
	void CreditSequence::Update(Engine::GameObject::ObjectContext& a_context)
	{
		// カーソルの固定を切る(固定したままだとスクロールバーを掴めない)
		if (m_isReleaseCursorLock && a_context.pServices && a_context.pServices->pInputManager)
		{
			if (a_context.pServices->pInputManager->IsCursorLockActive())
			{
				a_context.pServices->pInputManager->SetCursorCentered(false);
			}
		}

		UpdateScroll(a_context);
		UpdateBack(a_context);
	}

	//======================================================================================
	// スクロール
	//--------------------------------------------------------------------------------------
	// 先にバーを今の位置へ置いてから、バーの操作・ホイール・キーの順に受け取り、最後に置き直す
	//======================================================================================
	void CreditSequence::UpdateScroll(Engine::GameObject::ObjectContext& a_context)
	{
		ApplyScroll(a_context);

		// スクロールバー : 掴む / 溝を押す
		const float _maxScroll = GetMaxScroll();
		if (_maxScroll > 0.0f)
		{
			float _rate = m_scroll / _maxScroll;
			if (m_scrollBar.Update(a_context, _rate)) SetScroll(_rate * _maxScroll);
		}

		if (a_context.pServices && a_context.pServices->pInputManager)
		{
			const auto& _input = *a_context.pServices->pInputManager;

			// ホイール : 奥へ回す(正)と上へ戻る。画面のどこで回してもよい(動かすものは1つだけ)
			const float _wheel = _input.GetWheelDelta();
			if (_wheel != 0.0f) SetScroll(m_scroll - _wheel * m_wheelStep);

			// キー / スティック : 上が正なので、上へ倒すと戻る。倒した量に合わせて流す
			if (_input.IsGameInputEnable())
			{
				const float _axisY = _input.GetAxisState(m_scrollAction).y;
				if (std::abs(_axisY) > 0.1f) SetScroll(m_scroll - _axisY * m_keyScrollSpeed * a_context.dt);
			}
		}

		ApplyScroll(a_context);
	}

	void CreditSequence::ApplyScroll(Engine::GameObject::ObjectContext& a_context)
	{
		// 中身 : スクロールしたぶん上へ(画面の Y は下が正)。見える範囲の外は切り抜く
		if (auto* _pContent = Picker::Find<UIBase>(a_context.pObjectManager, m_contentGUID))
		{
			_pContent->SetRuntimeOffset({ 0.0f, -m_scroll });
			_pContent->SetClipRect({ { 0.0f, m_viewTop }, { 1.0e5f, m_viewBottom } });
		}

		// スクロールバー : 見える範囲の右に縦いっぱい。中身が収まっていれば出さない
		const float _maxScroll = GetMaxScroll();
		m_scrollBar.SetVisible(a_context, _maxScroll > 0.0f);
		m_scrollBar.Place(a_context,
			{ m_barRight - m_barWidth, m_viewTop }, { m_barWidth, m_viewBottom - m_viewTop },
			(_maxScroll > 0.0f) ? (m_scroll / _maxScroll) : 0.0f);
	}

	float CreditSequence::GetMaxScroll() const
	{
		return std::max(0.0f, m_contentHeight - (m_viewBottom - m_viewTop));
	}

	void CreditSequence::SetScroll(float a_scroll)
	{
		m_scroll = std::clamp(a_scroll, 0.0f, GetMaxScroll());
	}

	//======================================================================================
	// 戻る
	//======================================================================================
	void CreditSequence::UpdateBack(Engine::GameObject::ObjectContext& a_context)
	{
		if (m_isClosing) return;
		if (!a_context.pServices || !a_context.pServices->pInputManager) return;

		const auto& _input = *a_context.pServices->pInputManager;
		if (_input.IsGameInputEnable() && _input.IsPress(m_backAction)) ReserveClose(a_context);
	}

	void CreditSequence::ReserveClose(Engine::GameObject::ObjectContext& a_context)
	{
		if (m_isClosing) return;
		if (!a_context.pServices || !a_context.pServices->pSceneManager) return;

		m_isClosing = true;
		m_scrollBar.CancelDrag();

		// 自分を外すだけ。後ろのホームは残っているので続きから動き出す
		a_context.pServices->pSceneManager->ReserveChangeScene(Core::DEFAULT_GUID, Engine::Scene::ESceneChangeType::Pop);
	}

	//======================================================================================
	// 解放 : ずらしと切り抜きを戻し、カーソルの固定を設定値へ戻す
	//======================================================================================
	void CreditSequence::Release(Engine::GameObject::ObjectContext& a_context)
	{
		if (auto* _pContent = Picker::Find<UIBase>(a_context.pObjectManager, m_contentGUID))
		{
			_pContent->SetRuntimeOffset({ 0.0f, 0.0f });
			_pContent->ClearClipRect();
		}

		if (!m_isReleaseCursorLock) return;
		if (!a_context.pServices || !a_context.pServices->pInputManager) return;

		const bool _isLocked = a_context.pServices->pInputManager->GetConfig().isCursorLockedToCenter;
		a_context.pServices->pInputManager->SetCursorCentered(_isLocked);
	}

	//======================================================================================
	// シリアライズ
	//======================================================================================
	void CreditSequence::Archive(Engine::Persistence::Archive& a_ar, Engine::GameObject::ObjectContext& /*a_context*/)
	{
		a_ar.GUIDField("ContentGUID", m_contentGUID);
		a_ar.Field("ContentHeight", m_contentHeight);
		a_ar.Field("ViewTop", m_viewTop);
		a_ar.Field("ViewBottom", m_viewBottom);
		m_scrollBar.Archive(a_ar, "Bar");	// BarTrackGUID / BarThumbGUID / BarThumbLength など
		a_ar.Field("BarRight", m_barRight);
		a_ar.Field("BarWidth", m_barWidth);
		a_ar.Field("WheelStep", m_wheelStep);
		a_ar.Field("KeyScrollSpeed", m_keyScrollSpeed);
		Game::ActionField(a_ar, "BackActionName", m_backAction);
		Game::ActionField(a_ar, "ScrollActionName", m_scrollAction);
		a_ar.Field("IsReleaseCursorLock", m_isReleaseCursorLock);

		if (a_ar.IsLoading())
		{
			// 開くのは一番上から
			m_scroll = 0.0f;
			m_isClosing = false;
			m_scrollBar.CancelDrag();
		}
	}

	//======================================================================================
	// インスペクター
	//======================================================================================
	void CreditSequence::DrawInspector(Engine::GameObject::ObjectContext& a_context)
	{
		auto* _pObjectManager = a_context.pObjectManager;

		Engine::EditorField::Header("Content");
		Picker::DrawCombo<UIBase>("Content", _pObjectManager, m_contentGUID);
		Engine::EditorField::Tooltip("中身の UI。置いた位置が一番上までスクロールしたときの位置");
		Engine::EditorField::Field("ContentHeight (px)", m_contentHeight, 1.0f, 0.0f, 50000.0f);
		Engine::EditorField::Tooltip("中身の高さ。最後の行が見える範囲の下端に来るまでスクロールできる");

		Engine::EditorField::Header("View");
		Engine::EditorField::Field("ViewTop (px)", m_viewTop, 1.0f, 0.0f, 4096.0f);
		Engine::EditorField::Field("ViewBottom (px)", m_viewBottom, 1.0f, 0.0f, 4096.0f);
		Engine::EditorField::Tooltip("見える範囲(画面の Y)。外へ出た文字は切り抜く");
		Engine::EditorField::Value("Scroll", "%.0f / %.0f", m_scroll, GetMaxScroll());

		Engine::EditorField::Header("ScrollBar");
		m_scrollBar.DrawInspector(a_context, "Bar");
		Engine::EditorField::Field("BarRight (px)", m_barRight, 1.0f, 0.0f, 4096.0f);
		Engine::EditorField::Field("BarWidth (px)", m_barWidth, 0.1f, 1.0f, 200.0f);

		Engine::EditorField::Header("Input");
		Engine::EditorField::Field("WheelStep (px)", m_wheelStep, 1.0f, 0.0f, 1024.0f);
		Engine::EditorField::Field("KeyScrollSpeed (px/s)", m_keyScrollSpeed, 1.0f, 0.0f, 10000.0f);
		Engine::EditorField::Field("BackAction", m_backAction);
		Engine::EditorField::Field("ScrollAction", m_scrollAction);
		Engine::EditorField::Tooltip("スクロールに使う軸(上が正)。既定は BottonMove(矢印キー / 左スティック)");
		Engine::EditorField::Field("ReleaseCursorLock", m_isReleaseCursorLock);
	}
}
