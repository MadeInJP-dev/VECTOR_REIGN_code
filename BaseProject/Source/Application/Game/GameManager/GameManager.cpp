#include "GameManager.h"

#include "Engine/DevTool/IDevTool.h"

// エンジン
#include "Engine/MainEngine.h"
#include "Engine/Graphics/GraphicsEngine.h"

// シーン関係
#include "Engine/Scene/SceneManager/SceneManager.h"

// ECS関係
#include "Engine/ECS/ECSEngine.h"
#include "Engine/ECS/World/World.h"
#include "Application/GameModule/GameModule.h"
#include "Application/WorldResource/GameDataResource.h"
#include "Application/WorldResource/UserDataResource.h"
#include "Application/WorldResource/DebugCommandResource.h"

// ECS外オブジェクト(クラスメタマネージャー / 登録するクラス)
#include "Engine/GameObject/ObjectMetaRegistry/ObjectMetaRegistry.h"
#include "Application/Object/UI/HUD/CombatReticleHUD/CombatReticleHUD.h"
#include "Application/Object/UI/HUD/TargetBoxHUD/TargetBoxHUD.h"
#include "Application/Object/UI/HUD/AimReticleHUD/AimReticleHUD.h"
#include "Application/Object/UI/HUD/HitEffectHUD/HitEffectHUD.h"
#include "Application/Object/UI/HUD/ScoreHUD/ScoreHUD.h"
#include "Application/Object/UI/HUD/WaveAnnounceHUD/WaveAnnounceHUD.h"
#include "Application/Object/UI/HUD/BattleHUD/BattleHUD.h"
#include "Application/Object/Sequence/Menu/ResultSequence/ResultSequence.h"
#include "Application/Object/UI/HUD/MissileLockBoxHUD/MissileLockBoxHUD.h"
#include "Application/Object/UI/Widget/UIButton/UIButton.h"
#include "Application/Object/UI/Widget/UIRadioButton/UIRadioButton.h"
#include "Application/Object/UI/Widget/UIElement/UIElement.h"
#include "Application/Object/UI/Widget/UIScrollHandle/UIScrollHandle.h"
#include "Application/Object/UI/Core/UIScreen.h"
#include "Application/Object/UI/Widget/UIGauge/UIGauge.h"
#include "Application/Object/UI/Screen/Option/OptionHUD.h"
#include "Application/Object/UI/Screen/SideMenu/SideMenu.h"
#include "Application/Object/UI/Navigation/UINavigationGroup/UINavigationGroup.h"
#include "Application/Object/Sequence/Menu/TitleSequence/TitleSequence.h"
#include "Application/Object/Sequence/Menu/LoadingSequence/LoadingSequence.h"
#include "Application/Object/Sequence/Menu/HomeSequence/HomeSequence.h"
#include "Application/Object/Sequence/Menu/GarageSequence/GarageSequence.h"
#include "Application/Object/Sequence/Menu/GarageSequence/Attachment/AttachmentPointList.h"
#include "Application/Object/Sequence/Menu/GarageSequence/Attachment/AttachmentPoint/AttachmentPoint.h"
#include "Application/Object/Sequence/Menu/GarageSequence/Attachment/AttachmentPoint/AttachmentInformation/AttachmentList.h"
#include "Application/Object/Sequence/Menu/GarageSequence/Attachment/AttachmentPoint/AttachmentInformation/PerformanceView.h"
#include "Application/Object/Sequence/Menu/PauseSequence/PauseSequence.h"
#include "Application/Object/Sequence/Menu/CreditSequence/CreditSequence.h"
#include "Application/Object/Sequence/Menu/MissionSelect/MissionSelect.h"
#include "Application/Object/Scene/AmbientDustObject/AmbientDustObject.h"
#include "Application/Object/Scene/PlayerSpawner/PlayerSpawner.h"
#include "Application/Object/Scene/TitleRunBackdrop/TitleRunBackdrop.h"
#include "Application/Object/Scene/ECSBenchmark/ECSBenchmark.h"
#include "Application/Object/UI/Navigation/ControlNavigation/ControlNavigation.h"
#include "Application/Object/Sequence/InputGuide/InputGuide.h"
#include "Application/Object/Scene/Boundary/Boundary.h"
#include "Application/Object/Sequence/Stage/SceneSequence/SceneSequence.h"
#include "Application/Object/Controller/SwarmBossController/SwarmBossController.h"
#include "Application/Object/Controller/HumanoidBossController/HumanoidBossController.h"
#include "Application/Object/Core/EmptyObject/EmptyObject.h"

// App
#include "Application/Game/UserData/UserData.h"
#include "Application/Game/InputActions/InputManager/InputActionManager.h"
#include "Application/Game/MouseCursor/MouseCursor.h"
#include "Application/Game/DebugKeys/DebugKeys.h"
#include "Application/Game/FPSDisplay/FPSDisplay.h"

// エディター

namespace App::Game
{
	//======================================================================================
	// ゲーム設定ファイルの置き場所
	//
	// 持っているのは「起動時に立ち上げるシーン」と「既定の出撃構成」だけ。アセットではないので
	// AssetDatabase には載せず、エンジン設定(EngineData)と同じく Asset/Data の下へ直接置く。
	//======================================================================================
	namespace
	{
		constexpr const char* GAME_SETTING_DIR  = "Asset/Data/Game";
		constexpr const char* GAME_SETTING_NAME = "GameData";
		constexpr const char* GAME_SETTING_EXT  = "gmdt";

		//======================================================================================
		// ECS外オブジェクト(GameObject)のクラスをメタマネージャーへ登録する。
		// 登録したクラスはシーンの保存/読み込みと、エディターの AddObject 一覧で使われる。
		// 新しいオブジェクトクラスを追加したら、ここに RegisterType を足すこと。
		//
		// タイプIDは第2引数の「登録名」のハッシュなので、どこへ足しても、
		// 並べ替えても既存シーンには影響しない。逆に登録名を変えるとIDが変わるため、
		// 名前を変えるときは、保存済みのシーン・プレハブの TypeIndex も書き換えること。
		//======================================================================================
		void RegisterObjectTypes(Engine::GameObject::ObjectMetaRegistry& a_registry)
		{
			a_registry.RegisterType<App::Object::EmptyObject2D>("EmptyObject2D");						// 見た目を持たない 2D の入れ物。UI などを下に置いてフォルダのようにまとめ、まとめて動かす・隠す
			a_registry.RegisterType<App::Object::CombatReticleHUD>("CombatReticleHUD");
			a_registry.RegisterType<App::Object::TargetBoxHUD>("TargetBoxHUD");
			a_registry.RegisterType<App::Object::SceneSequence>("SceneSequence");
			a_registry.RegisterType<App::Object::AimReticleHUD>("AimReticleHUD");
			a_registry.RegisterType<App::Object::HitEffectHUD>("HitEffectHUD");
			a_registry.RegisterType<App::Object::MissileLockBoxHUD>("MissileLockBoxHUD");
			a_registry.RegisterType<App::Object::UIButton>("UIButton");						// 押せるUI。押されて何をするかは SetOnClick で外から差し込む
			a_registry.RegisterType<App::Object::UIElement>("UIElement");						// 振る舞いを持たない UI(背景・見出し・窓・入れ物)。見た目は飾りで決まる。カーソルを遮るかは1つずつの設定
			a_registry.RegisterType<App::Object::TitleSequence>("TitleSequence");				// タイトル画面の進行役。ボタンへ「押されたらシーンを切り替える」を差し込む
			a_registry.RegisterType<App::Object::AmbientDustObject>("AmbientDustObject");		// カメラに追従する空間のチリ。環境光・フォグ・空はシーン(SceneAmbient)の持ち物
			a_registry.RegisterType<App::Object::ScoreHUD>("ScoreHUD");						// スコアの表示。数える側(ScoreSystem)とは分かれていて、ここは出すだけ
			a_registry.RegisterType<App::Object::ResultSequence>("ResultSequence");			// リザルト画面の進行役。ホームのボタンへ「押されたらタイトルへ」を差し込む
			a_registry.RegisterType<App::Object::HomeSequence>("HomeSequence");				// ホーム画面の進行役。ステージセレクト(一覧・詳細・出撃)と倉庫のボタンを束ねる
			a_registry.RegisterType<App::Object::PauseSequence>("PauseSequence");				// ポーズ画面の進行役。重ねたシーンを閉じる側(重ねるのは SceneSequence)
			a_registry.RegisterType<App::Object::CreditSequence>("CreditSequence");			// クレジット画面の進行役。文字を流し、戻るで閉じる(重ねるのは HomeSequence)
			a_registry.RegisterType<App::Object::MissionSelect>("MissionSelect");				// ミッションセレクト。ホームから出し入れされ、選ぶと確認ボックスを出して出撃する
			a_registry.RegisterType<App::Object::UIGauge>("UIGauge");							// ゲージ(HP / オーバーヒート / ブーストなど)。表示だけで、値は持ち主(BattleHUD・LoadingSequence・NumericMutate)が SetValue で入れる
			a_registry.RegisterType<App::Object::WaveAnnounceHUD>("WaveAnnounceHUD");			// ウェーブが出た合図(何番目かの表示と音)
			a_registry.RegisterType<App::Object::BattleHUD>("BattleHUD");						// 戦闘 HUD。PlayerHUDResource の値を、GUID で指したゲージへ毎フレーム入れる(見た目はゲージ側)
			a_registry.RegisterType<App::Object::SwarmBossController>("SwarmBossController");	// 群れのボス。リーダー→小隊長→ボイドを生成して束ねる
			a_registry.RegisterType<App::Object::HumanoidBossController>("HumanoidBossController");	// 人型ボス。プレハブを出し、プレイヤーの入力と同じ形で動かす(ミサイルは肩の武器へ頼む)
			a_registry.RegisterType<App::Object::LoadingSequence>("LoadingSequence");			// ロード画面の進行役。読み込みの進み具合をゲージへ流す
			a_registry.RegisterType<App::Object::PlayerSpawner>("PlayerSpawner");				// プレイヤーのスポナー。シーンの始まりにプレハブから出し、カメラの追従先へつなぐ
			a_registry.RegisterType<App::Object::OptionHUD>("OptionHUD");						// 設定画面。専用シーンに置き、開く側が Push する。パネル(ゲーム・グラフィック・サウンド・入力)を抱え、選んだ1つをスクロールして出す
			a_registry.RegisterType<App::Object::GarageSequence>("GarageSequence");			// ガレージの進行役。カメラ・戻る・引き出し線・構えを持ち、子の AttachmentPointList を進める
			a_registry.RegisterType<App::Object::Garage::AttachmentPointList>("AttachmentPointList");	// ガレージの武器を選ぶ部分。全体と寄りを切り替え、子の項目・一覧・性能の板を束ねる
			a_registry.RegisterType<App::Object::Garage::AttachmentPoint>("AttachmentPoint");		// ガレージの取り付け口1つ。選べる武器・箱・寄ったときのカメラの目標値を持つ
			a_registry.RegisterType<App::Object::Garage::AttachmentList>("AttachmentList");		// ガレージの武器の一覧。ホバーで機体の武器を付け替えて見せ、押すと装備する(出撃構成を書き換える)
			a_registry.RegisterType<App::Object::Garage::PerformanceView>("PerformanceView");		// ガレージの性能の板。ホバー中(無ければ装備中)の武器の性能を、装備中のものと並べて出す
			a_registry.RegisterType<App::Object::Boundary>("Boundary");						// 行ける範囲の境界。近づいた面だけが見えてくる壁を描く(外へ出さないのはシステム側)
			a_registry.RegisterType<App::Object::SideMenu>("SideMenu");						// カーソルを乗せると開く横のメニュー(ホームの左上)。開閉だけを持ち、中のボタンは進行役が差し込む
			a_registry.RegisterType<App::Object::TitleRunBackdrop>("TitleRunBackdrop");		// タイトルの背景。出した機体を床の上でブーストさせ続け、板1枚の床を足元へ寄せてカメラで追う
			a_registry.RegisterType<App::Object::ECSBenchmark>("ECSBenchmark");						// ECS の負荷テスト(TestECS シーン)。四角い魚を群れで泳がせ、匹数を増やしながら時間を測って ECSBenchmarkReport.txt へ書く
			a_registry.RegisterType<App::Object::UINavigationGroup>("UINavigationGroup");		// キー・パッドで UI を順に選ぶ。最初の UI だけを持ち、各 UI の前・次をたどる
			a_registry.RegisterType<App::Object::ControlNavigation>("ControlNavigation");	// 画面下部の操作説明(Enter で決定など)。今できる操作の項目だけを帯の左端から詰めて並べる
			a_registry.RegisterType<App::Object::InputGuide>("InputGuide");					// 戦闘中の左下の操作説明。最初は一定時間出し、その後は Tab で板と札を入れ替える(ユーザー設定で切れる)
			a_registry.RegisterType<App::Object::UIRadioButton>("UIRadioButton");				// 並んだ選択肢のうち1つだけが選ばれている押せる UI。選ばれているかで飾りを出し分ける(組は UIRadioGroup)
			a_registry.RegisterType<App::Object::UIScrollHandle>("UIScrollHandle");				// 押して引く UI(スクロールバーのつまみと溝)。押している間を知らせるだけで、値はスクロールバー側が動かす
			a_registry.RegisterType<App::Object::UIScreen>("UIScreen");						// パネル(画面のまとまり)の根。開いた順に UIManager が積み、モーダルなら外の UI を塞ぐ
		}

		// 起動時に開くシーンの2項目 : ゲーム設定の頭にある。
		// 読み書き(ArchiveGameSetting)と書き出しの確認(ReadStartupScenesFromBinary)で同じキーを使う
		void ArchiveStartupScenes(Engine::Persistence::Archive& a_ar, Core::GUID& a_first, Core::GUID& a_loading)
		{
			a_ar.Field("m_farstScene", a_first);
			a_ar.Field("m_loadingScene", a_loading);
		}
	}

	void App::Game::GameManager::Init(Engine::MainEngine& a_engine)
	{
		m_pEngine = &a_engine;

		// ゲーム設定(起動時に立ち上げるシーン・既定の出撃構成)の読み込み
		LoadGameSetting();

		// 出撃構成は既定のものから始める(ホームで選び直せば上書きされる)
		m_gameData.loadout = m_defaultLoadout;

		CreateGameServices();
		RegisterObjectTypes(*m_pEngine->GetEngineServices().pObjectRegistry);
		SetupGameModule();
		StartFirstScene();

		// エディター関数登録
		if (auto* _pDevTool = m_pEngine->RefDevTool())
			_pDevTool->RegisterEditFunc(
			[&]()
			{
				if (Engine::EditorField::WindowScope _window{ "GameSetting" })
				{
					DrawGameSettingEdit();
				}
			}
		);
	}

	// ユーザーデータ・入力設定・カーソル・FPS の表示・デバッグキー
	void App::Game::GameManager::CreateGameServices()
	{
		// ユーザーデータの復元
		if (!m_upUserData)
		{
			m_upUserData = std::make_unique<UserData>();
			m_upUserData->Load();

			// プレイヤーの設定(音量・画面・FPS・視点)をエンジンへ入れる。
			// エンジン設定は書き換えず、作り手の値の上へ重ねる
			m_upUserData->ApplyAll(*m_pEngine);
		}

		// 入力設定の復元
		if (!m_upInputActionManager)
		{
			m_upInputActionManager = std::make_unique<Input::InputActionManager>();
			m_upInputActionManager->Init(m_upUserData.get(), m_pEngine->RefInputManager());
		}

		// マウスカーソル
		if (!m_upMouseCursor)
		{
			m_upMouseCursor = std::make_unique<MouseCursor>();
			m_upMouseCursor->Init(&m_pEngine->GetEngineServices());
		}

		// FPS の表示 : 出すかどうかはユーザーデータが決める
		if (!m_upFPSDisplay)
		{
			m_upFPSDisplay = std::make_unique<FPSDisplay>();
			m_upFPSDisplay->Init(*m_pEngine);
		}

		// デバッグキー : 起動設定で切っていれば作らない(ワールドへ入口も置かれないので、受け取る側も何もしない)
		if (!m_upDebugKeys && DebugKeys::IsEnabled())
		{
			m_upDebugKeys = std::make_unique<DebugKeys>();
			m_upDebugKeys->Init(*m_pEngine);
		}
	}

	//======================================================================================
	// ECS へゲーム側の登録の入口を渡す(中身は Application/GameModule/)。
	//
	// シーンをまたぐ記録(m_gameData)の入口もここで各ワールドへ置く。
	// 使う側(システム・オブジェクト)はワールドから GameDataResource で引く。
	// ユーザーデータ(設定画面が書き換えるもの)も同じく UserDataResource で引かせる。
	// デバッグキーの命令(Development まで)は DebugCommandResource で、キーを作ったときだけ置く
	//======================================================================================
	void App::Game::GameManager::SetupGameModule()
	{
		Engine::ECS::GameModule _gameModule = {};
		_gameModule.registerComponents = &App::GameModule::RegisterComponents;
		_gameModule.registerResources = &App::GameModule::RegisterResources;
		_gameModule.registerSystems = &App::GameModule::RegisterSystems;
		_gameModule.setupWorld =
			[pGameData = &m_gameData,
			 pUserData = m_upUserData.get(),
			 pInputActionManager = m_upInputActionManager.get(),
			 pDebugCommands = m_upDebugKeys ? &m_upDebugKeys->GetCommands() : nullptr](Engine::ECS::World& a_world)
			{
				a_world.AddResource<App::WorldResource::GameDataResource>();
				a_world.RefResource<App::WorldResource::GameDataResource>().pGameData = pGameData;

				a_world.AddResource<App::WorldResource::UserDataResource>();
				auto& _userDataResource = a_world.RefResource<App::WorldResource::UserDataResource>();
				_userDataResource.pUserData = pUserData;
				_userDataResource.pInputActionManager = pInputActionManager;

				if (pDebugCommands)
				{
					a_world.AddResource<App::WorldResource::DebugCommandResource>();
					a_world.RefResource<App::WorldResource::DebugCommandResource>().pCommands = pDebugCommands;
				}

				App::GameModule::SetupWorldResources(a_world);
			};
		m_pEngine->RefECSEngine()->SetGameModule(std::move(_gameModule));
	}

	//======================================================================================
	// ロード画面
	//
	// スタックの外で常駐させ、シーンの読み込みが長引いたときだけ重ねて出す。
	// ワールドを作るのでワールドの作り手を差し込んだ後に置くこと。
	// 最初のシーンより先に渡しておくと、最初のシーンの読み込みにも間に合いやすい
	//======================================================================================
	void App::Game::GameManager::StartFirstScene()
	{
		m_pEngine->RefSceneManager()->SetLoadingScreen(
			*m_pEngine->GetEngineServices().pResourceManager, m_loadingScene);

		// 最初のシーンを挿入
		if (m_farstScene.IsValid())
		{
			m_pEngine->RefSceneManager()->ReserveChangeScene(m_farstScene, Engine::Scene::ESceneChangeType::Push);
		}
		else
		{
			ENGINE_ERRLOG(false,"初めのシーンが設定されていません");
		}
	}
	void GameManager::Update(float a_dt)
	{	
		ENGINE_PROFILE_SCOPE("GameUpdate");

		// マウスカーソルの位置決め。
		// ゲームモードかどうかで出し方が変わるので、モード切替(Application::ToggleAppMode)の後で呼ばれるここで決める
		if (m_upMouseCursor) m_upMouseCursor->Update();

		// デバッグキー : 予約はシーンの更新で拾われるので、その前に立てて後で下ろす
		if (m_upDebugKeys) m_upDebugKeys->Update(m_upUserData.get());

		// シーンマネージャーの更新
		const auto& _services = m_pEngine->GetEngineServices();
		m_pEngine->RefSceneManager()->Update(*_services.pResourceManager, a_dt);

		if (m_upDebugKeys) m_upDebugKeys->EndUpdate();

		// FPS の表示 : 設定画面で変えたぶんもこのフレームから効く
		if (m_upFPSDisplay) m_upFPSDisplay->Update(m_upUserData.get());
	}
	void GameManager::Draw()
	{
		ENGINE_PROFILE_SCOPE("GameDraw");

		// シーンの描画 : 描画命令を積むだけで実行はしない
		m_pEngine->RefSceneManager()->Draw();

		// FPS の表示はシーンのUIより手前、デバッグの表示より奥
		if (m_upFPSDisplay) m_upFPSDisplay->SubmitUI(m_pEngine->RefGraphicsEngine());

		// デバッグキーの情報の表示はシーンのUIより手前、マウスカーソルより奥
		if (m_upDebugKeys) m_upDebugKeys->SubmitUI(m_pEngine->RefGraphicsEngine());

		// マウスカーソルはどのUIよりも手前に出したいので、シーンのUIを積み終えた最後に積む
		if (m_upMouseCursor)
		{
			if (auto* _pGE = m_pEngine->RefGraphicsEngine())
			{
				m_upMouseCursor->SubmitUI(_pGE->RefDrawSubmitter());
			}
		}
	}
	void GameManager::Release()
	{
		// フォントの参照を返す。リソースの解放(MainEngine::Release)より前であること
		if (m_upDebugKeys)
		{
			m_upDebugKeys->Release();
			m_upDebugKeys.reset();
		}

		// フォントの参照を返す。リソースの解放(MainEngine::Release)より前であること
		if (m_upFPSDisplay)
		{
			m_upFPSDisplay->Release();
			m_upFPSDisplay.reset();
		}

		// カーソル画像の参照を返す。リソースの解放(MainEngine::Release)より前であること
		if (m_upMouseCursor)
		{
			m_upMouseCursor->Release();
			m_upMouseCursor.reset();
		}
	}
	//======================================================================================
	// ゲーム設定の読み込み / 保存
	//
	// 中身は初回シーンのGUIDが1つだけ。エディターで選び直したら Save ボタンで書き戻す。
	//======================================================================================
	void GameManager::LoadGameSetting()
	{
		Engine::Persistence::Archive _arch(
			Engine::Persistence::Archive::EMode::Load,
			GAME_SETTING_DIR, GAME_SETTING_NAME, GAME_SETTING_EXT);

		ArchiveGameSetting(_arch);
	}
	void GameManager::SaveGameSetting()
	{
		Engine::Persistence::Archive _arch(
			Engine::Persistence::Archive::EMode::Save,
			GAME_SETTING_DIR, GAME_SETTING_NAME, GAME_SETTING_EXT);

		ArchiveGameSetting(_arch);
	}
	GameManager::StartupScenes GameManager::ReadStartupScenesFromBinary()
	{
		StartupScenes _scenes = {};

		Engine::Persistence::Archive _arch(
			Engine::Persistence::Archive::EMode::Load,
			GAME_SETTING_DIR, GAME_SETTING_NAME, GAME_SETTING_EXT,
			Engine::Persistence::Archive::EArchiveFormat::Binary);

		ArchiveStartupScenes(_arch, _scenes.first, _scenes.loading);
		return _scenes;
	}
	void GameManager::ArchiveGameSetting(Engine::Persistence::Archive& a_ar)
	{
		ArchiveStartupScenes(a_ar, m_farstScene, m_loadingScene);

		// ※ 追加は末尾に。バイナリは順次読みなので途中に挿すと既存データが全部ずれる
		a_ar.Field("defaultLoadoutBody", m_defaultLoadout.bodyPrefabGUID);
		a_ar.Field("defaultLoadoutRightHand", m_defaultLoadout.rightHandWeaponPrefabGUID);
		a_ar.Field("defaultLoadoutLeftHand", m_defaultLoadout.leftHandWeaponPrefabGUID);
		a_ar.Field("defaultLoadoutShoulder", m_defaultLoadout.shoulderWeaponPrefabGUID);
		a_ar.Field("defaultLoadoutLeftShoulder", m_defaultLoadout.leftShoulderWeaponPrefabGUID);
	}
	//======================================================================================
	// ゲーム設定の編集UI
	//
	// 選んだ時点では覚えるだけで、ファイルへ残すのは Save ボタン
	//======================================================================================
	void GameManager::DrawGameSettingEdit()
	{
		Engine::EditorField::Value("Farst Scene", "%s", m_farstScene.String().c_str());

		Engine::EditorField::AssetField(
			m_pEngine->GetEngineServices(),
			"##FarstScene",
			Engine::Resource::EAssetType::Scene,
			m_farstScene);

		Engine::EditorField::Value("Loading Scene", "%s", m_loadingScene.String().c_str());

		Engine::EditorField::AssetField(
			m_pEngine->GetEngineServices(),
			"##LoadingScene",
			Engine::Resource::EAssetType::Scene,
			m_loadingScene);
		Engine::EditorField::Tooltip("読み込みが長引いたときに重ねて出すシーン。反映は次の起動から");

		//------------------------------------------------------------------
		// 既定の出撃構成
		//
		// 選び直したら今の出撃構成(GlobalGameContext)にもすぐ入れる。
		// エディターでゲームシーンを開き直したときに、そのまま試せるようにするため
		//------------------------------------------------------------------
		Engine::EditorField::Line();
		Engine::EditorField::Header("Default Loadout");

		const auto& _services = m_pEngine->GetEngineServices();
		bool _isLoadoutChanged = false;
		_isLoadoutChanged |= Engine::EditorField::AssetField(_services, "Body", Engine::Resource::EAssetType::Prefab, m_defaultLoadout.bodyPrefabGUID);
		Engine::EditorField::Tooltip("取り付け口(WeaponMountComponent)を持つ機体。未設定なら PlayerSpawner のプレハブをそのまま出す");
		_isLoadoutChanged |= Engine::EditorField::AssetField(_services, "Right Hand", Engine::Resource::EAssetType::Prefab, m_defaultLoadout.rightHandWeaponPrefabGUID);
		_isLoadoutChanged |= Engine::EditorField::AssetField(_services, "Left Hand", Engine::Resource::EAssetType::Prefab, m_defaultLoadout.leftHandWeaponPrefabGUID);
		_isLoadoutChanged |= Engine::EditorField::AssetField(_services, "Right Shoulder", Engine::Resource::EAssetType::Prefab, m_defaultLoadout.shoulderWeaponPrefabGUID);
		_isLoadoutChanged |= Engine::EditorField::AssetField(_services, "Left Shoulder", Engine::Resource::EAssetType::Prefab, m_defaultLoadout.leftShoulderWeaponPrefabGUID);
		Engine::EditorField::Tooltip("反映は次にゲームシーンを開いたとき(プレイヤーを出すのはシーンの始まり)");

		if (_isLoadoutChanged) m_gameData.loadout = m_defaultLoadout;

		Engine::EditorField::Line();

		if (Engine::EditorField::Button("Save"))
		{
			SaveGameSetting();
		}
	}
	GameManager::GameManager()
	{}
	GameManager::~GameManager()
	{}
}