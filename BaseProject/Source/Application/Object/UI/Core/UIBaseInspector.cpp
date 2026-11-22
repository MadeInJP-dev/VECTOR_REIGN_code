//==========================================================================================
// UIBase のエディター用の処理(インスペクター・ギズモ)
//
// 実行時の処理(UIBase.cpp)と分けてある。中身の編集欄はそれぞれの持ち主が持つ :
//   アンカー       … UIAnchor::DrawInspector
//   カーソルへの反応・項目移動 … UISelectable(UISelectableInspector.cpp)
//   飾り(UIマテリアル込み) … Decoration::UIDecoration::DrawInspector / DrawGizmo
//   演出          … UITransition::DrawSettingsInspector
// ここはそれを並べ、UIBase でしか分からないもの(判定を受けるか・取り合いの結果・飾りの組)を足す
//==========================================================================================
#include "UIBase.h"

#include "Engine/ECS/Schedule/SystemContext.h"	// ObjectContext が運ぶサービス群
#include "Engine/Graphics/GraphicsEngine.h"
#include "Engine/MainEngine.h"
#include "Engine/EditorField/EditorField.h"
#include "Engine/GameObject/ObjectManager/ObjectManager.h"	// 親を引く(画面での値の表示)


namespace App::Object
{
	//======================================================================================
	// インスペクター
	//======================================================================================
	void UIBase::DrawInspector(Engine::GameObject::ObjectContext& a_context)
	{
		if (!a_context.pServices) return;
		if (!a_context.pServices->pMainEngine || !a_context.pServices->pResourceManager) return;

		// ウィンドウサイズの取得
		const auto* _pGraphicsEngine = a_context.pServices->pMainEngine->RefGraphicsEngine();
		const float _w = static_cast<float>(_pGraphicsEngine->GetRenderWidth());
		const float _h = static_cast<float>(_pGraphicsEngine->GetRenderHeight());

		// 表示するか : 出し分けを持つ画面(ホームなど)は進行役がここを切り替える
		// SetVisible を通すので、出し入れの演出を付けていればここで確かめられる
		bool _isVisible = m_isVisible;
		if (Engine::EditorField::Field("Visible", _isVisible)) SetVisible(_isVisible);
		Engine::EditorField::Tooltip("切ると描画も入力も止まる");

		// 自分は出す指示なのに、上のパネルが隠れているせいで出ていないことが分かるようにする
		if (m_isVisible && !IsVisibleInHierarchy(a_context))
		{
			Engine::EditorField::WarningText("上にある親が隠れているため出ていません");
		}

		// HUD か : プレイヤーが設定画面で HUD を消すと一緒に消える
		Engine::EditorField::Field("IsHUD", m_isHUD);
		Engine::EditorField::Tooltip("プレイヤーが設定画面で HUD を消したとき、一緒に描かれなくなる(照準・ゲージなど)");

		// 子の状態にも反応するか : 行の中の部品を選ぶと、行の飾りも Hovered / Pressed で反応する
		Engine::EditorField::Field("ReactToChildren", m_isReactToChildren);
		Engine::EditorField::Tooltip("下の UI が乗られている・選ばれている・押されている間、自分の飾りもその状態で反応する(行ごと光らせるなど)");

		// 当たり判定を受けるか : 当たったかどうかは飾りのボディが答える
		Engine::EditorField::Field("HitTarget", m_isHitTarget);
		Engine::EditorField::Tooltip("立てると、ボディ(Hit Body)を持つ飾りにカーソルが重なっているかで当たりを取る。切るとカーソルが乗らない");

		// 置き場所
		m_anchor.DrawInspector(_w, _h);

		// アンカーの位置・回転・倍率は親から見た値。親が居るときは画面での値も出しておく
		if (const Engine::GameObject::BaseObject* _pParent = (RefObjectManager() ? RefObjectManager()->RefObject(GetParentHandle()) : nullptr))
		{
			const UIAnchor _worldAnchor = CalcWorldAnchor();
			Engine::EditorField::HelpText("Screen : Pos(%.1f, %.1f) Rot %.1f Scale %.2f Layer %.1f",
				_worldAnchor.pixelPos.x, _worldAnchor.pixelPos.y, _worldAnchor.rotation, _worldAnchor.scale, _worldAnchor.layer);
			Engine::EditorField::Tooltip("上の値は親(%s)から見たもの。こちらは親の行列を掛けた画面での値", _pParent->GetDisplayName());
		}

		// カーソルへの反応と項目移動(反応する UI = UISelectable だけ)
		DrawSelectableInspector(a_context);

		// 出し入れと合図の演出
		DrawTransitionInspector();

		Engine::EditorField::Line();

		// 飾り
		DrawDecorationListInspector(a_context);
	}

	//======================================================================================
	// 出し入れと合図の演出
	//--------------------------------------------------------------------------------------
	// 確認用のボタンは Visible を変えずに流すだけ。Hide を流し終えると元どおり出る
	//======================================================================================
	void UIBase::DrawTransitionInspector()
	{
		Engine::EditorField::Header("Transition");

		m_transition.DrawSettingsInspector();

		if (Engine::EditorField::SmallButton("Play Show")) m_transition.PlayShow();
		Engine::EditorField::SameLine();
		if (Engine::EditorField::SmallButton("Play Hide")) m_transition.PlayHide();
		Engine::EditorField::SameLine();
		if (Engine::EditorField::SmallButton("Play Pulse")) m_transition.PlayPulse();
	}

	//======================================================================================
	// 飾りの一覧
	//--------------------------------------------------------------------------------------
	// 描く順は配列順なので、並べ替えがそのまま重なり順になる。
	// 開いている1つだけ中身を出す形にしてあるのは、飾りが増えると
	// 全部展開したときにインスペクターが縦に流れて使えなくなるため
	//======================================================================================
	void UIBase::DrawDecorationListInspector(Engine::GameObject::ObjectContext& a_context)
	{
		Engine::EditorField::Header("Decorations");

		// どちらの組を編集するか(コントローラー用を持つときだけ選べる)
		DrawDecorationSetInspector(a_context);

		if (!a_context.pServices) return;

		// 片方の組にだけ足したエレメントが、もう片方の別のエレメントと同じ番号にならないように
		SyncDecorationIdFloors();

		Engine::EditorField::IDScope _id(m_isEditGamepadSet ? "GamepadSet" : "KeyboardSet");
		RefEditDecoration().DrawInspector(*a_context.pServices);
	}

	//======================================================================================
	// 飾りの組(キーボード用 / コントローラー用)
	//--------------------------------------------------------------------------------------
	// コントローラー用は既定の組の写しから作る(番号ごと写すので、ゲージの中身などを
	// 番号で指したまま出し分けられる)。外すと戻せないので Ctrl を押している間だけ効かせる。
	//
	// 編集する組を切り替えると、確かめ用の表示もその組へ合わせる(編集している絵が見えるように)。
	// 実行時と同じく最後に触ったデバイスに従わせたいときは Preview を Auto へ戻す
	//======================================================================================
	void UIBase::DrawDecorationSetInspector(Engine::GameObject::ObjectContext& a_context)
	{
		if (!m_opGamepadDecoration)
		{
			if (Engine::EditorField::CreateButton("Add Gamepad Decorations"))
			{
				CreateGamepadDecorations();
				m_isEditGamepadSet = true;
				m_decorationPreview = EDecorationPreview::Gamepad;
				UpdateShownDecorationSet(a_context);
			}
			Engine::EditorField::Tooltip("コントローラーを触っている間だけ出す飾りの組を作る(今の飾りの写しから)");
			return;
		}

		// ---- 編集する組 ----
		bool _isEditGamepadSet = m_isEditGamepadSet;
		if (Engine::EditorField::RadioButton("Keyboard", !_isEditGamepadSet)) _isEditGamepadSet = false;
		Engine::EditorField::SameLine();
		if (Engine::EditorField::RadioButton("Gamepad", _isEditGamepadSet)) _isEditGamepadSet = true;
		Engine::EditorField::Tooltip("編集する飾りの組。Gamepad はコントローラーを触っている間だけ出る");

		if (_isEditGamepadSet != m_isEditGamepadSet)
		{
			m_isEditGamepadSet = _isEditGamepadSet;
			m_decorationPreview = m_isEditGamepadSet ? EDecorationPreview::Gamepad : EDecorationPreview::KeyboardMouse;
		}

		// ---- 外す ----
		Engine::EditorField::SameLine();
		if (Engine::EditorField::DeleteButton("Remove Gamepad") && Engine::EditorField::IsCtrlDown())
		{
			RemoveGamepadDecorations();
			m_decorationPreview = EDecorationPreview::Auto;
			UpdateShownDecorationSet(a_context);
			return;
		}
		Engine::EditorField::Tooltip("Ctrl+クリックでコントローラー用の組を外す(どちらのデバイスでも既定の組を出す)");

		// ---- 確かめ用の表示(保存しない) ----
		Engine::EditorField::Field("Preview", m_decorationPreview);
		Engine::EditorField::Tooltip("Auto は実行時と同じく、最後に触ったデバイスに従う");

		// 止めている間は PreUpdate が回らないので、ここでも決め直す
		UpdateShownDecorationSet(a_context);

		Engine::EditorField::HelpText("Showing : %s", IsShowingGamepadDecorations() ? "Gamepad" : "Keyboard");
	}

	Decoration::UIDecoration& UIBase::RefEditDecoration()
	{
		return (m_isEditGamepadSet && m_opGamepadDecoration) ? *m_opGamepadDecoration : m_decoration;
	}

	//======================================================================================
	// ギズモ : シーンビュー上にドラッグ可能なハンドルを出してピクセル座標を編集する
	//======================================================================================
	bool UIBase::DrawGizmo(const Engine::GameObject::ObjectGizmoContext& a_ctx, Engine::GameObject::ObjectContext& a_context)
	{
		if (a_ctx.viewportSize.x <= 0.0f || a_ctx.viewportSize.y <= 0.0f) return false;
		if (!a_context.pServices || !a_context.pServices->pMainEngine) return false;

		// ウィンドウサイズの取得
		const auto* _pGraphicsEngine = a_context.pServices->pMainEngine->RefGraphicsEngine();
		const float _w = static_cast<float>(_pGraphicsEngine->GetRenderWidth());
		const float _h = static_cast<float>(_pGraphicsEngine->GetRenderHeight());
		if (_w <= 0.0f || _h <= 0.0f) return false;

		// 飾りのボディの枠と、開いている飾りのハンドル。
		// アンカーのハンドルより先に置くこと : 重なったときは先に置いたほうが掴まれるので、
		// OffsetPos が 0 の飾り(アンカーと同じ位置)でも飾りのほうを動かせる
		RefEditDecoration().DrawGizmo(a_ctx, MakeParentTransform(), MakeParentOption(), _w, _h);

		// ゲーム内ピクセル(左上原点) から シーンビュー上ピクセルへ。
		// ハンドルは画面でのピボット位置を指す(アンカーの値は親から見たものなので、親の行列を掛けてから)
		const Math::Vector2 _pixelPos = GetWorldPixelPos();

		Math::Vector2 _handle = {};
		_handle.x = a_ctx.viewportPos.x + (_pixelPos.x / _w) * a_ctx.viewportSize.x;
		_handle.y = a_ctx.viewportPos.y + (_pixelPos.y / _h) * a_ctx.viewportSize.y;

		// ギズモハンドルの半径 : ピクセル
		static const float HANDLE_RADIUS = 9.0f;

		// ドラッグ中はマウス位置からピクセル座標を逆算して更新
		Math::Vector2 _mouse = {};
		if (Engine::EditorField::ScreenHandle("##UIGizmo", _handle, HANDLE_RADIUS, _mouse))
		{
			const float _u = (_mouse.x - a_ctx.viewportPos.x) / a_ctx.viewportSize.x;	// 0..1
			const float _v = (_mouse.y - a_ctx.viewportPos.y) / a_ctx.viewportSize.y;	// 0..1
			SetWorldPixelPos({ std::clamp(_u * _w, 0.0f, _w), std::clamp(_v * _h, 0.0f, _h) });
		}

		return true;
	}
}
