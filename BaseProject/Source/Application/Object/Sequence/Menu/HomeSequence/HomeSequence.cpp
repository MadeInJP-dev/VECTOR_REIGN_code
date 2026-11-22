#include "HomeSequence.h"

#include "Engine/ECS/Schedule/SystemContext.h"	// ObjectContext が運ぶサービス群
#include "Engine/GameObject/ObjectManager/ObjectManager.h"
#include "Engine/Input/InputManager/InputManager.h"
#include "Engine/Scene/SceneManager/SceneManager.h"
#include "Engine/MainEngine.h"
#include "Engine/EditorField/EditorField.h"

#include "Application/Object/ObjectPicker.h"
#include "Application/Object/UI/Core/UIBase.h"
#include "Application/Object/UI/Widget/UIButton/UIButton.h"
#include "Application/Object/UI/Core/UIScreen.h"
#include "Application/Object/UI/Manager/UIManager.h"
#include "Engine/ECS/World/World.h"
#include "Application/Object/UI/Screen/SideMenu/SideMenu.h"
#include "Application/Object/Sequence/Menu/MissionSelect/MissionSelect.h"
#include "Application/Object/UI/Navigation/ControllNavigation/ControllNavigation.h"

//==========================================================================================
// HomeSequence
//
// タイトルの次に来る画面。持っているのは「今どこを見ているか」だけ。
//
// ・ボタンはシーンへ置いたものを GUID で引く(TitleSequence と同じ)
//     押されて何をするかをここが差し込むので、ボタン側はホームの知識を持たない。
//
// ・「押したら出すオブジェクト」は GUID の配列
//     一覧の中身は出される側(MissionSelect)が持つ。ここは出し入れするだけ。
//     出す相手の型を知らずに済むよう、BaseObject::SetVisible を通す。
//
// ・切り替えはコールバックからその場で行う
//     頼まれごとを覚えて次の更新で処理する形にすると、押してから1フレーム遅れて出る。
//     コールバックの中では ObjectContext を持てないので、差し込むときに
//     マネージャーを一緒に掴ませてある(シングルトンを名指ししないための経路は保つ)。
//
// ・カーソルの中央固定を切る
//     プレイ中は視点操作のためにカーソルを毎フレーム画面中央へ戻している。
//     そのままではカーソルを動かせず、中央のボタン以外を狙えない。
//==========================================================================================
namespace App::Object
{
	//======================================================================================
	// 更新
	//======================================================================================
	void HomeSequence::Update(Engine::GameObject::ObjectContext& a_context)
	{
		//==============================================================
		// カーソルの固定を切る
		//--------------------------------------------------------------
		// 他所で固定を入れ直されてもホームの間は切れているように、毎フレーム見る
		//==============================================================
		if (m_isReleaseCursorLock && a_context.pServices && a_context.pServices->pInputManager)
		{
			if (a_context.pServices->pInputManager->IsCursorLockActive())
			{
				a_context.pServices->pInputManager->SetCursorCentered(false);
			}
		}

		// ボタンへの差し込みと戻る(パネル → OnBack)
		SequenceBase::Update(a_context);

		// 今できる操作の説明
		UpdateControllNavigation(a_context);

		// BGM : 初回で鳴らし始め、フェードを進める
		m_bgm.Update(a_context);
	}

	//======================================================================================
	// ボタンへ押下時の処理を差し込む
	//--------------------------------------------------------------------------------------
	// SequenceBase が最初の更新で1回だけ呼ぶ。見つからないボタンは知らせるだけで待たない。
	// 切り替えはコールバックからその場で行う(押した瞬間に出る)
	//======================================================================================
	void HomeSequence::BindButtons(Engine::GameObject::ObjectContext& a_context)
	{
		using Engine::Scene::ESceneChangeType;
		auto* _pObjectManager = a_context.pObjectManager;

		// トップ / セレクト
		BindButton(a_context, m_missionSelectButtonGUID, "MissionSelectButton",
			[this, _pObjectManager]() { SetMode(EHomeMode::MissionSelect, _pObjectManager); });

		// ガレージ(押せるかどうかは ApplyVisible が設定値とシーンの有無を見て切り替える)
		BindButton(a_context, m_warehouseButtonGUID, "WarehouseButton",
			[this]() { ReserveScene(RefContext(), m_garageSceneGUID, ESceneChangeType::Replace, "Garage"); });

		BindButton(a_context, m_backButtonGUID, "BackButton",
			[this, _pObjectManager]() { SetMode(EHomeMode::Home, _pObjectManager); });

		// 左上のメニュー(SideMenu)のボタン : 設定とクレジットは重ね(閉じるのは重ねた側)、タイトルへは切り替える
		BindButton(a_context, m_optionButtonGUID, "OptionButton",
			[this]() { ReserveScene(RefContext(), m_optionSceneGUID, ESceneChangeType::Push, "Option"); });
		BindButton(a_context, m_creditButtonGUID, "CreditButton",
			[this]() { ReserveScene(RefContext(), m_creditSceneGUID, ESceneChangeType::Push, "Credit"); });
		BindButton(a_context, m_titleButtonGUID, "TitleButton",
			[this]() { ReserveScene(RefContext(), m_titleSceneGUID, ESceneChangeType::Replace, "Title"); });
		BindButton(a_context, m_quitButtonGUID, "QuitButton",
			[this]() { ReserveQuitGame(RefContext()); });

		// そろったところで、今のモードの見た目にしておく
		ApplyVisible(_pObjectManager);
	}

	//======================================================================================
	// 戻る : パネルで閉じるものが無かったとき
	//--------------------------------------------------------------------------------------
	// 左上のメニュー・出撃の確認がパネル(UIScreen)なら、ここへ来る前に UIManager::Back が閉じている。
	// パネルになっていない旧シーンでも同じ順(メニュー → 出撃の確認 → ミッションセレクト)で閉じるよう、ここでも見る。
	// 閉じる処理はそれぞれのボタン(CANCEL・BACK)を押したときと同じものを呼ぶ
	//======================================================================================
	void HomeSequence::OnBack(Engine::GameObject::ObjectContext& a_context)
	{
		auto* _pObjectManager = a_context.pObjectManager;

		if (auto* _pSideMenu = Picker::Find<SideMenu>(_pObjectManager, m_sideMenuGUID); _pSideMenu && _pSideMenu->IsOpen())
		{
			_pSideMenu->Close();
			return;
		}

		if (auto* _pMissionSelect = FindMissionSelect(_pObjectManager); _pMissionSelect && _pMissionSelect->IsConfirmOpen())
		{
			_pMissionSelect->CancelConfirm();
			return;
		}

		if (m_mode == EHomeMode::MissionSelect)
		{
			SetMode(EHomeMode::Home, _pObjectManager);
		}
	}

	bool HomeSequence::HasBackTarget(const Engine::GameObject::ObjectContext& a_context) const
	{
		auto* _pObjectManager = a_context.pObjectManager;

		const auto* _pSideMenu = Picker::Find<SideMenu>(_pObjectManager, m_sideMenuGUID);
		if (_pSideMenu && _pSideMenu->IsOpen()) return true;

		const auto* _pMissionSelect = FindMissionSelect(_pObjectManager);
		if (_pMissionSelect && _pMissionSelect->IsConfirmOpen()) return true;

		return m_mode == EHomeMode::MissionSelect;
	}

	//======================================================================================
	// 操作説明 : 戻るを、今できるかどうかで出し入れする
	//--------------------------------------------------------------------------------------
	// メニュー(SideMenu の開閉)はどこでもできるので、操作説明の側で出しっぱなしにしてある。
	// 決定は ControllNavigation が、キーで項目を選べる(UINavigationGroup が出ている)ときだけ出す
	//======================================================================================
	void HomeSequence::UpdateControllNavigation(Engine::GameObject::ObjectContext& a_context)
	{
		auto* _pNavigation = Picker::Find<ControllNavigation>(a_context.pObjectManager, m_controllNavigationGUID);
		if (!_pNavigation) return;

		// 戻る : 閉じる相手があるとき(パネル、またはメニュー・確認・セレクト)
		_pNavigation->SetActionEnabled(m_backAction, CanGoBack(a_context));
	}

	MissionSelect* HomeSequence::FindMissionSelect(Engine::GameObject::ObjectManager* a_pObjectManager) const
	{
		for (const Core::GUID& _guid : m_missionObjectGUIDVec)
		{
			if (auto* _pMissionSelect = Picker::Find<MissionSelect>(a_pObjectManager, _guid)) return _pMissionSelect;
		}
		return nullptr;
	}

	//======================================================================================
	// 見ている場所を切り替える
	//======================================================================================
	void HomeSequence::SetMode(EHomeMode a_mode, Engine::GameObject::ObjectManager* a_pObjectManager)
	{
		m_mode = a_mode;
		ApplyVisible(a_pObjectManager);
	}

	//======================================================================================
	// 今のモードに合わせて表示を切り替える
	//--------------------------------------------------------------------------------------
	// 消して作り直すのではなく SetVisible で出し入れする。
	// 非表示のUIは描画も入力も止まるので、裏で押せてしまうことがない。
	//
	// トップ・ミッションセレクトのパネル(UIScreen)を指していれば、パネルを開け閉めし、
	// パネルの中の UI は1つずつ触らない(パネルの表示に従う)。パネルを持たない旧シーンは1つずつ出し入れする
	//======================================================================================
	void HomeSequence::ApplyVisible(Engine::GameObject::ObjectManager* a_pObjectManager)
	{
		if (a_pObjectManager == nullptr) return;

		const bool _isHome = (m_mode == EHomeMode::Home);

		UIScreen* _pTopScreen = Picker::Find<UIScreen>(a_pObjectManager, m_topScreenGUID);
		UIScreen* _pSelectScreen = Picker::Find<UIScreen>(a_pObjectManager, m_missionSelectScreenGUID);

		// パネル : 見せるほうを後に開いて、積み重ねの上に来るようにする
		if (_pTopScreen && !_isHome) SetScreenOpen(*_pTopScreen, false);
		if (_pSelectScreen && _isHome) SetScreenOpen(*_pSelectScreen, false);
		if (_pTopScreen && _isHome) SetScreenOpen(*_pTopScreen, true);
		if (_pSelectScreen && !_isHome) SetScreenOpen(*_pSelectScreen, true);

		// トップのボタン
		SetVisibleOutsideScreen(Picker::Find<Engine::GameObject::BaseObject>(a_pObjectManager, m_missionSelectButtonGUID), _isHome, _pTopScreen);
		SetVisibleOutsideScreen(Picker::Find<Engine::GameObject::BaseObject>(a_pObjectManager, m_warehouseButtonGUID), _isHome, _pTopScreen);

		// ガレージのシーンが無ければ押せない状態(灰色)にしておく
		if (auto* _pButton = Picker::Find<UIButton>(a_pObjectManager, m_warehouseButtonGUID))
		{
			_pButton->SetInteractable(m_isWarehouseInteractable && m_garageSceneGUID.IsValid());
		}

		// 戻るボタンはミッションセレクト側
		SetVisibleOutsideScreen(Picker::Find<Engine::GameObject::BaseObject>(a_pObjectManager, m_backButtonGUID), !_isHome, _pSelectScreen);

		// トップでだけ出すもの
		for (const Core::GUID& _guid : m_homeUIGUIDVec)
		{
			SetVisibleOutsideScreen(Picker::Find<Engine::GameObject::BaseObject>(a_pObjectManager, _guid), _isHome, _pTopScreen);
		}

		// 押したときに出すもの(MissionSelect など)
		for (const Core::GUID& _guid : m_missionObjectGUIDVec)
		{
			SetVisibleOutsideScreen(Picker::Find<Engine::GameObject::BaseObject>(a_pObjectManager, _guid), !_isHome, _pSelectScreen);
		}
	}

	//======================================================================================
	// 1つ出し入れする
	//--------------------------------------------------------------------------------------
	// パネルの中にある UI は飛ばす(パネルが閉じれば一緒に隠れ、開けば自分の Visible で出る)。
	// UI でない部品(MissionSelect など)は、自分の出し入れで中の処理を止めるので、パネルの中でも出し入れする
	//======================================================================================
	void HomeSequence::SetVisibleOutsideScreen(Engine::GameObject::BaseObject* a_pObject, bool a_isVisible, const UIScreen* a_pScreen) const
	{
		if (!a_pObject) return;

		if (a_pScreen && Core::TypeInfo::Cast<const UIBase>(a_pObject))
		{
			const Engine::GameObject::ObjectManager* _pManager = a_pObject->GetObjectManager();
			for (Engine::GameObject::ObjectHandle _handle = a_pObject->GetHandle(); _pManager && _handle.IsValid(); _handle = _pManager->GetParent(_handle))
			{
				if (_handle == a_pScreen->GetHandle()) return;
			}
		}

		a_pObject->SetVisible(a_isVisible);
	}

	void HomeSequence::SetScreenOpen(UIScreen& a_screen, bool a_isOpen)
	{
		Engine::ECS::World* _pWorld = RefObjectManager() ? RefContext().pWorld : nullptr;
		if (_pWorld && _pWorld->HasResource<UIManager>())
		{
			UIManager& _manager = _pWorld->RefResource<UIManager>();
			if (a_isOpen)	_manager.Open(a_screen);
			else			_manager.Close(a_screen);
			return;
		}
		a_screen.SetVisible(a_isOpen);
	}

	//======================================================================================
	// 解放 : カーソルの固定を設定値へ戻す
	//======================================================================================
	void HomeSequence::Release(Engine::GameObject::ObjectContext& a_context)
	{
		// 借りているBGMを返す
		m_bgm.Release(a_context);

		if (!m_isReleaseCursorLock) return;
		if (!a_context.pServices) return;
		if (!a_context.pServices->pInputManager) return;

		// ホームで切ったぶんを戻す。切りっぱなしにすると、
		// 出撃先で視点操作のカーソル固定が効かなくなる
		const bool _isLocked =
			a_context.pServices->pInputManager->GetConfig().isCursorLockedToCenter;

		a_context.pServices->pInputManager->SetCursorCentered(_isLocked);
	}

	//======================================================================================
	// シリアライズ
	//======================================================================================
	void HomeSequence::Archive(Engine::Persistence::Archive& a_ar, Engine::GameObject::ObjectContext& /*a_context*/)
	{
		//----------------------------------------------------------------------
		// ボタン
		//----------------------------------------------------------------------
		a_ar.GUIDField("MissionSelectButtonGUID", m_missionSelectButtonGUID);
		a_ar.GUIDField("WarehouseButtonGUID", m_warehouseButtonGUID);
		a_ar.GUIDField("BackButtonGUID", m_backButtonGUID);

		//----------------------------------------------------------------------
		// 出し分け
		//----------------------------------------------------------------------
		a_ar.GUIDVectorField("HomeUIGUIDs", m_homeUIGUIDVec);
		a_ar.GUIDVectorField("MissionObjectGUIDs", m_missionObjectGUIDVec);

		//----------------------------------------------------------------------
		// ふるまい
		//----------------------------------------------------------------------
		a_ar.Field("IsWarehouseInteractable", m_isWarehouseInteractable);
		a_ar.Field("IsReleaseCursorLock", m_isReleaseCursorLock);

		m_bgm.Archive(a_ar);

		// ---- ここから下は後から足したもの : 追加は必ず末尾へ ----
		// 区切りを持たない古い .ob* には無いので読まない
		if (!a_ar.IsLegacyLayout())
		{
			a_ar.GUIDField("OptionButtonGUID", m_optionButtonGUID);
			a_ar.GUIDField("TitleButtonGUID", m_titleButtonGUID);
			a_ar.GUIDField("QuitButtonGUID", m_quitButtonGUID);
			a_ar.GUIDField("OptionSceneGUID", m_optionSceneGUID);
			a_ar.GUIDField("TitleSceneGUID", m_titleSceneGUID);
			a_ar.GUIDField("GarageSceneGUID", m_garageSceneGUID);
			Game::ActionField(a_ar, "BackActionName", m_backAction);
			a_ar.GUIDField("SideMenuGUID", m_sideMenuGUID);
			a_ar.GUIDField("ControllNavigationGUID", m_controllNavigationGUID);
			a_ar.GUIDField("CreditButtonGUID", m_creditButtonGUID);
			a_ar.GUIDField("CreditSceneGUID", m_creditSceneGUID);
			a_ar.GUIDField("TopScreenGUID", m_topScreenGUID);
			a_ar.GUIDField("MissionSelectScreenGUID", m_missionSelectScreenGUID);
		}

		if (a_ar.IsLoading())
		{
			// 指し先が変わったので差し込み直す。開くのはトップから
			RequestRebind();
			m_mode = EHomeMode::Home;
		}
	}

	//======================================================================================
	// インスペクター
	//======================================================================================
	void HomeSequence::DrawInspector(Engine::GameObject::ObjectContext& a_context)
	{
		auto* _pObjectManager = a_context.pObjectManager;

		//----------------------------------------------------------------------
		// 今どこを見ているか
		//----------------------------------------------------------------------
		// エディターでは押して切り替えられないので、ここから切り替えて配置を見る
		//----------------------------------------------------------------------
		Engine::EditorField::Header("Mode");

		EHomeMode _mode = m_mode;
		if (Engine::EditorField::Field("Mode", _mode))
		{
			SetMode(_mode, _pObjectManager);
		}
		Engine::EditorField::Tooltip("配置を見るときはここで切り替える(保存はされない)");

		//----------------------------------------------------------------------
		// ボタン
		//----------------------------------------------------------------------
		Engine::EditorField::Header("Buttons");

		if (Picker::DrawCombo<UIButton>("MissionSelect", _pObjectManager, m_missionSelectButtonGUID)) RequestRebind();
		if (Picker::DrawCombo<UIButton>("Garage", _pObjectManager, m_warehouseButtonGUID))            RequestRebind();
		if (Picker::DrawCombo<UIButton>("Back", _pObjectManager, m_backButtonGUID))                   RequestRebind();

		if (Engine::EditorField::Field("GarageInteractable", m_isWarehouseInteractable))
		{
			// その場で見た目へ反映する
			ApplyVisible(_pObjectManager);
		}
		Engine::EditorField::Tooltip("ガレージのシーンが未設定なら、立っていても押せない");
		Engine::EditorField::AssetField(*a_context.pServices, "GarageScene", Engine::Resource::EAssetType::Scene, m_garageSceneGUID);
		Engine::EditorField::Tooltip("GARAGE を押したときに切り替えるシーン");

		//----------------------------------------------------------------------
		// 左上のメニュー(SideMenu の中のボタン)
		//----------------------------------------------------------------------
		Engine::EditorField::Header("Menu");

		if (Picker::DrawCombo<UIButton>("Option", _pObjectManager, m_optionButtonGUID)) RequestRebind();
		if (Picker::DrawCombo<UIButton>("Credit", _pObjectManager, m_creditButtonGUID)) RequestRebind();
		if (Picker::DrawCombo<UIButton>("Title", _pObjectManager, m_titleButtonGUID))   RequestRebind();
		if (Picker::DrawCombo<UIButton>("Quit", _pObjectManager, m_quitButtonGUID))     RequestRebind();
		Engine::EditorField::Tooltip("起動モードによらず、アプリを閉じる");

		Engine::EditorField::AssetField(*a_context.pServices, "OptionScene", Engine::Resource::EAssetType::Scene, m_optionSceneGUID);
		Engine::EditorField::Tooltip("Option を押したときに重ねる設定画面のシーン");
		Engine::EditorField::AssetField(*a_context.pServices, "CreditScene", Engine::Resource::EAssetType::Scene, m_creditSceneGUID);
		Engine::EditorField::Tooltip("Credit を押したときに重ねるクレジットのシーン");
		Engine::EditorField::AssetField(*a_context.pServices, "TitleScene", Engine::Resource::EAssetType::Scene, m_titleSceneGUID);
		Engine::EditorField::Tooltip("Title を押したときに切り替えるタイトルのシーン");

		//----------------------------------------------------------------------
		// 戻る・操作説明
		//----------------------------------------------------------------------
		Engine::EditorField::Header("Back");

		Engine::EditorField::Field("BackAction", m_backAction);
		Engine::EditorField::Tooltip("押すと手前にあるものから1つ閉じる : メニュー → 出撃の確認 → ミッションセレクト");
		Picker::DrawCombo<SideMenu>("SideMenu", _pObjectManager, m_sideMenuGUID);
		Engine::EditorField::Tooltip("左上のメニュー。開いていれば戻るで閉じる");
		Picker::DrawCombo<ControllNavigation>("ControllNavigation", _pObjectManager, m_controllNavigationGUID);
		Engine::EditorField::Tooltip("画面下部の操作説明。決定・戻るの項目を、今できるかどうかで出し入れする");

		//----------------------------------------------------------------------
		// 出し分け
		//----------------------------------------------------------------------
		Engine::EditorField::Header("Visible Group");

		Engine::EditorField::HelpText("トップ / ミッションセレクトのパネル(UIScreen)。指せばモードの切り替えはパネルの開け閉めになり、中の UI は1つずつ出し入れしない");
		if (Picker::DrawCombo<UIScreen>("Top Screen", _pObjectManager, m_topScreenGUID))					ApplyVisible(_pObjectManager);
		if (Picker::DrawCombo<UIScreen>("MissionSelect Screen", _pObjectManager, m_missionSelectScreenGUID))	ApplyVisible(_pObjectManager);

		Engine::EditorField::HelpText("トップでだけ出すもの(背景・ロゴ・見出しなど)");
		if (Picker::DrawList<Engine::GameObject::BaseObject>("Home Only", _pObjectManager, m_homeUIGUIDVec))
		{
			ApplyVisible(_pObjectManager);
		}

		Engine::EditorField::HelpText("MissionSelect ボタンを押したときに出すもの");
		if (Picker::DrawList<Engine::GameObject::BaseObject>("Mission Objects", _pObjectManager, m_missionObjectGUIDVec))
		{
			ApplyVisible(_pObjectManager);
		}

		//----------------------------------------------------------------------
		// その他
		//----------------------------------------------------------------------
		m_bgm.DrawInspector(a_context);

		Engine::EditorField::Header("Cursor");
		Engine::EditorField::Field("ReleaseCursorLock", m_isReleaseCursorLock);
		Engine::EditorField::Tooltip("ホームの間はカーソルの中央固定を切る");

		// 実行中の状態は表示のみ
		Engine::EditorField::Header("Runtime");
		Engine::EditorField::Value("Bound", "%s", IsBound() ? "yes" : "no");
	}
}
