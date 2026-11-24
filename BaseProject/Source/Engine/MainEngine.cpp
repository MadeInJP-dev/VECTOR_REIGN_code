#include "MainEngine.h"

#include "Engine/DevTool/IDevTool.h"

#include "Engine/Window/NativeWindow.h"
#include "Engine/Time/TimeManager.h"
#include "Engine/Time/HitchMonitor/HitchMonitor.h"
#include "Engine/Time/HangWatchdog/HangWatchdog.h"
#include "Resource/Manager/AssetDatabase/AssetDatabase.h"
#include "Resource/Manager/ResourceManager/ResourceManager.h"

#include "Engine/Graphics/D3D12/DescriptorHeapManager/DescriptorHeapManager.h"

#include "Engine/Graphics/Frame/RenderContext/RenderContext.h"
#include "Engine/Graphics/GraphicsEngine.h"
#include "Engine/Graphics/BackBuffer/BackBuffer.h"

#include "Engine/Graphics/Raytracing/RayEngine.h"

#include "Engine/Graphics/Particle/ParticleBufferManager.h"


#include "Config/ConfigRegistry.h"


#include "Audio/AudioManager.h"

#include "Input/InputManager/InputManager.h"

#include "JobSystem/JobSystem.h"
#include "JobSystem/Profile/ThreadProfiler.h"

#include "Physics/PhysicsEngine.h"

#include "ECS/ECSEngine.h"
#include "ECS/ECSSelfCheck.h"

#include "GameObject/ObjectMetaRegistry/ObjectMetaRegistry.h"

#include "Scene/SceneManager/SceneManager.h"
#include "Scene/BaseScene/BaseScene.h"


// DXGIのデバッグ機能(ライブオブジェクト報告)はここだけで使う。
// プリコンパイル済みヘッダーへ置くと全翻訳単位に広がるため
#pragma warning(push, 0)
#include <dxgidebug.h>
#pragma warning(pop)

namespace Engine
{
	namespace
	{
		// エンジン設定のファイル(JSON 固定。ConfigRegistry を参照)
		constexpr const char* ENGINE_CONFIG_FILE_PATH = "Asset/Data/Engine/EngineData.ojoptn";

		// ワーカーの本数。スレッド数の少ない CPU でも最低1本は動かす(符号なしのまま引くと桁あふれする)。
		// Jolt のワーカーが動くのは自前のジョブが待ち終わっている時間帯なので、どちらも同じ本数にする
		int GetWorkerThreadCount()
		{
			const int _hardwareThreads = static_cast<int>(std::thread::hardware_concurrency());
			return (std::max)(1, _hardwareThreads - 5);
		}
	}

	MainEngine::MainEngine()
	{}

	MainEngine::~MainEngine()
	{}

	//======================================================================================
	// 初期化 : 作る順番に意味があるので、並びを変えるときは各関数の頭のコメントを見る
	//======================================================================================
	void MainEngine::Init()
	{
		InitConfig();
		if (!InitPlatform()) return;
		if (!InitGraphicsDevice()) return;

		// 初期化中のGPU操作を積むコマンドリスト。最後に ExecuteImmediate で流す
		auto* _pCmdList = m_upGraphicsEngine->RefRenderDevice()->AcquireDirectCommandList();

		InitCoreSystems();

		// アセットマネージャー作成
		InitializeAssetDatabase();

		if (!InitGraphics(_pCmdList)) return;

		// アプリ寿命のサービス一式 : エディターもワールドもここを見る
		BuildEngineServices();

		if (!InitDevTool()) return;

		// ダイレクトキューの実行
		m_upGraphicsEngine->RefRenderDevice()->ExecuteImmediate(_pCmdList);

		InitHangWatchdog();
	}

	// リソースマネージャー・エンジン設定・起動設定
	void MainEngine::InitConfig()
	{
		// リソースマネージャー(とアセットデータベース)。
		// 誰よりも先に作る : ほかのマネージャーやシーンは作られた時点からこれを使う
		m_upResourceManager = std::make_unique<Resource::ResourceManager>();

		// エンジン設定の読み込み。
		// 値は各システムが持ち、持ち主を作った直後に登録すると読んである値が流し込まれる
		m_upConfigRegistry = std::make_unique<Config::ConfigRegistry>();
		m_upConfigRegistry->Load(ENGINE_CONFIG_FILE_PATH);

		m_appMode = EAppMode::Game;

		// 起動設定 : 次の起動から効く項目はここで決まり、終わるまで変わらない
		m_upConfigRegistry->Register("BuildConfig", "Engine::MainEngine", Config::EConfigCategory::Project, m_editBuildConfig);
		m_buildConfig = m_editBuildConfig;
		LogBuildConfig();
	}

	// 入力・ウィンドウ・時間 : D3D のデバッグレイヤーもデバイスより先にここで有効にする
	bool MainEngine::InitPlatform()
	{
		// インプット初期化
		m_upInputManager = std::make_unique<Input::InputManager>();
		m_upConfigRegistry->Register("InputConfig", "Engine::Input::InputManager", Config::EConfigCategory::Input, m_upInputManager->RefConfig());
		m_upInputManager->Init();

		// D3D のデバッグレイヤーはデバイスを作る前に有効にする
		if (m_buildConfig.isD3DDebugLayer)
		{
			ComPtr<ID3D12Debug> _debug;
			if (SUCCEEDED(D3D12GetDebugInterface(IID_PPV_ARGS(&_debug))))
			{
				_debug->EnableDebugLayer();
			}
		}

		// ウィンドウクラスの生成
		m_upWindow = std::make_unique<Window::NativeWindow>();
		m_upConfigRegistry->Register("WindowConfig", "Engine::Window::NativeWindow", Config::EConfigCategory::Window, m_upWindow->RefConfig());
		const auto& _winConfig = m_upWindow->GetConfig();

		// フォーカスの出入りで入力を止める・戻す。
		// ウィンドウは入力を知らないので、作る前にここでつないでおく(作った瞬間にも届くため)
		m_upWindow->SetFocusCallback(
			[pInputManager = m_upInputManager.get()](bool a_isActive)
			{
				pInputManager->SetActive(a_isActive);
			});

		Window::WindowDesc _desc = {};
		_desc.width = static_cast<UINT>(_winConfig.windowWidth);
		_desc.height = static_cast<UINT>(_winConfig.windowHeight);
		_desc.titleName = Core::String::ToWideString(_winConfig.windowTitle);
		_desc.className = L"AppWindow";
		_desc.windowMode = _winConfig.windowMode;
		if (!m_upWindow->Create(_desc))
		{
			ENGINE_ERRLOG(false, "ウィンドウ作成失敗");
			return false;
		}

		// タイムマネージャークラスの生成
		m_upTimeManager = std::make_unique<Time::TimeManager>();
		m_upConfigRegistry->Register("TimeConfig", "Engine::Time::TimeManager", Config::EConfigCategory::Window, m_upTimeManager->RefConfig());
		m_upTimeManager->Init();

		// 60FPS を割ったフレームの記録 : 受け口はワーカーが動き出す前に登録する
		m_upHitchMonitor = std::make_unique<Time::HitchMonitor>();
		m_upHitchMonitor->Init();
		m_upHitchMonitor->SetEnabled(m_buildConfig.isHitchLog);
		return true;
	}

	bool MainEngine::InitGraphicsDevice()
	{
		// 描画周りの器を先に作る。
		// デバイス・コマンドキュー・ディスクリプタヒープ・バックバッファはどれもグラフィックスエンジンの持ち物で、
		// 他のD3Dオブジェクトはすべてデバイスから作るので、何よりも先に用意する
		m_upGraphicsEngine = std::make_unique<Graphics::GraphicsEngine>();
		if (!m_upGraphicsEngine->InitDevice(m_buildConfig.isD3DDebugLayer))
		{
			ENGINE_ERRLOG(false, "デバイスの作成に失敗");
			return false;
		}
		return true;
	}

	// ジョブ・ECS・シーン・物理・音 : 描画に関係しない土台
	void MainEngine::InitCoreSystems()
	{
		// ジョブシステム起動
		m_upJobSystem = std::make_unique<Thread::JobSystem>();
		m_upJobSystem->Init(static_cast<uint32_t>(GetWorkerThreadCount()));

		// 非同期ロードの実行先として登録する。
		// ResourceManager 側からエンジンのシングルトンを引かせないよう、ここで渡す
		m_upResourceManager->SetJobSystem(m_upJobSystem.get());

		// ECS 基盤の動作確認。結果は ECSProfileLog.txt に出る
		// (型ごとの番号はプロセスに1組なので、本物の ECSEngine を作る前に済ませる)
		if (m_buildConfig.isECSProfileLog) ECS::RunSelfCheck();

		// ECS のアプリで1つのもの。ゲーム側の登録は GameManager::Init が渡す
		m_upECSEngine = std::make_unique<ECS::ECSEngine>();

		// ECS外オブジェクトのクラス情報。中身の登録はゲーム側(GameManager::Init)が行う
		m_upObjectRegistry = std::make_unique<GameObject::ObjectMetaRegistry>();

		// シーンの積み替え役。ワールドの作り手はゲーム側(GameManager::Init)が差し込む。
		// プレハブの読み込みは今のワールドからコンポーネントの型を引くので、ローダーの行き先として渡す
		m_upSceneManager = std::make_unique<Scene::SceneManager>(this);
		m_upResourceManager->SetSceneManager(m_upSceneManager.get());

		// Jolt 全体(アロケータ・型の登録・JobSystem)。シーンごとの空間は CreateSceneWorld が作る。
		// Jolt のワーカーが動くのは Physics フェーズの PhysicsWorld::Update の中だけで、
		// 自前のジョブはシステムの中で待ち終わっている時間帯なので、同じ本数にしておく
		m_upPhysicsEngine = std::make_unique<Physics::PhysicsEngine>();
		m_upPhysicsEngine->Init(GetWorkerThreadCount());

		// オーディオエンジンの初期化
		m_upAudioManager = std::make_unique<Audio::AudioManager>();
		// 出力の設定は作る前に流し込む(リミッターはオーディオエンジンを作るときにしか付けられない)
		m_upConfigRegistry->Register("AudioConfig", "Engine::Audio::AudioManager", Config::EConfigCategory::Audio, m_upAudioManager->RefConfig());
		m_upAudioManager->Init(m_upResourceManager.get());

		// サウンドの読み込み(SoundIO)はオーディオエンジンから作るので、ローダーの行き先として渡す
		m_upResourceManager->SetAudioEngine(m_upAudioManager->RefAudioEngine());

		// 音量はシーンが開くときに席を取って流し込む(SceneAudio)
	}

	// ディスクリプタヒープ・バックバッファ・描画周り
	bool MainEngine::InitGraphics(Graphics::D3D12::GraphicsCommandList* a_pCmdList)
	{
		// ディスクリプタヒープの初期化。
		// バックバッファのRTVを取るより前に用意しておく必要がある
		if (!m_upGraphicsEngine->InitDescriptorHeap())
		{
			ENGINE_ERRLOG(false, "ディスクリプタヒープマネージャーの初期化に失敗");
			return false;
		}

		// バックバッファの生成
		// バックバッファは「描画解像度」で作る。
		// レンダーグラフのテクスチャも WindowConfig の windowWidth/Height 基準で、
		// 最終段がバックバッファへ CopyResource するためサイズを一致させておく必要がある。
		// クライアント領域へはスワップチェインの STRETCH で伸ばされる。
		// スワップチェインは描画キューに紐づくので、InitDevice の後でないと作れない
		const auto& _winConfig = m_upWindow->GetConfig();
		m_upGraphicsEngine->CreateBackBuffer(
			m_upWindow->GetWindowHandle(),
			static_cast<UINT>(_winConfig.windowWidth),
			static_cast<UINT>(_winConfig.windowHeight)
		);

		// 描画周り初期化(パイプラインステート管理・パーティクル・レイトレワールドもここで作られる)
		Graphics::GraphicsEngineDesc _geDesc = {};
		_geDesc.width = static_cast<UINT>(_winConfig.windowWidth);
		_geDesc.height = static_cast<UINT>(_winConfig.windowHeight);
		_geDesc.pResourceManager = m_upResourceManager.get();
		m_upGraphicsEngine->Init(a_pCmdList, _geDesc);

		// 描画の設定は、持ち主(SceneView・DebugDraw)が Init で作られてから登録する
		m_upConfigRegistry->Register("SceneViewConfig", "Engine::Graphics::SceneView", Config::EConfigCategory::Graphics, m_upGraphicsEngine->RefSceneView()->RefConfig());
		m_upConfigRegistry->Register("DebugDrawConfig", "Engine::Graphics::DebugDraw", Config::EConfigCategory::Debug, m_upGraphicsEngine->RefDebugDraw()->RefConfig());
		return true;
	}

	bool MainEngine::InitDevTool()
	{
		// 開発ツール(エディター)初期化 : 差し込まれていなければツール無しで動く
		if (m_pDevTool && !m_pDevTool->Init(m_upWindow->GetWindowHandle(), m_upGraphicsEngine->RefDescriptorHeapManager(), m_upEngineServices.get()))
		{
			ENGINE_ERRLOG(false, "エディターの初期化に失敗");
			return false;
		}
		return true;
	}

	//======================================================================================
	// メインスレッドが止まったときの記録
	//
	// 止まったときに GPU の様子(フェンス・デバイス)と読み込み中の数も書く。
	// 見張り役のスレッドから呼ばれるので、引くのはどのスレッドから触ってもよいものだけ
	//======================================================================================
	void MainEngine::InitHangWatchdog()
	{
		m_upHangWatchdog = std::make_unique<Time::HangWatchdog>();
		m_upHangWatchdog->Init(
			[this]() -> std::string
			{
				std::string _text = {};
				if (m_upGraphicsEngine && m_upGraphicsEngine->RefRenderDevice())
				{
					_text += m_upGraphicsEngine->RefRenderDevice()->DescribeSyncState();
				}
				if (m_upResourceManager)
				{
					char _buf[128] = {};
					snprintf(_buf, sizeof(_buf), "  読み込み中のアセット(ジョブ) : %u\n", m_upResourceManager->GetInFlightLoadCount());
					_text += _buf;
				}
				return _text;
			});
		m_upHangWatchdog->SetEnabled(true);
	}

	void MainEngine::Release()
	{
		// 見張りは最初に止める : この先の後始末で止まって見えるのは正常
		if (m_upHangWatchdog) m_upHangWatchdog->Release();

		// 設定を保存(持ち主が壊れる前に)
		m_upConfigRegistry->Save();

		// シーンはアプリ側が先に解放している(SceneManager::Release)。ここからはプレハブを読まない
		m_upResourceManager->SetSceneManager(nullptr);

		// ジョブシステムの解放は最初に行う。
		// 走っているジョブはリソースやGPUリソースを触っているため、
		// それらを解放する前に必ずワーカーを止めきること
		m_upResourceManager->SetJobSystem(nullptr);
		m_upJobSystem->Release();

		// 遅いフレームの記録 : ワーカーが止まったので受け口を外せる
		m_upHitchMonitor->Release();

		// アプリケーション・上位層の解放

		// 再生中のサウンドインスタンスを破棄。
		// SoundEffectInstance は生成元の SoundEffect(= Resource::Sound) を
		// 参照しているため、リソース解放より先に片付ける。
		m_upAudioManager->ReleaseInstances();

		// リソースの解放（Sound = DirectX::SoundEffect もここで解放される）。
		// 実体(m_upResourceManager)はここでは捨てない : MainEngine が壊れるまで残す
		// (後から壊れるもの(エディターのプレビューなど)が場を外しに来る)
		m_upResourceManager->Release();

		m_upResourceManager->RefAssetDatabase().Release();

		// オーディオエンジンの解放。
		// SoundEffect が AudioEngine を参照しているため、必ずリソース解放の後に行う。
		m_upResourceManager->SetAudioEngine(nullptr);
		m_upAudioManager->Release();

		// 開発ツール(エディター・ImGui)解放
		if (m_pDevTool) m_pDevTool->Release();

		// Jolt 全体の解放。
		// すべての PhysicsWorld が消えた後でないといけない : シーンのワールドは
		// SceneManager::Release(このRelease より前)、エフェクトエディターのプレビューは
		// 直前の開発ツールの Release で消えている
		if (m_upPhysicsEngine)
		{
			m_upPhysicsEngine->Release();
			m_upPhysicsEngine.reset();
		}

		// グラフィックスエンジンの解放（RenderContextやPSO管理・パーティクル・レイトレワールドなどが持つリソースを解放）。
		// デバイス・ディスクリプタヒープ・バックバッファはまだ捨てない :
		// この後に解放されるものがビューを返してくる
		m_upGraphicsEngine->Release();

		// 遅延解放キューを空にする
		// 全GPU作業の完了を待ってから実行し、デバイスより先にリソースを解放しきる。
		// 待つのは最後の Present まで含めて : この後バックバッファ(スワップチェイン)を捨てるので、
		// フレームのフェンス(Presentより前に打たれる)を待つだけでは足りない
		m_upGraphicsEngine->RefRenderDevice()->WaitForGPUIdle();
		for (auto& _releaseQueue : m_releaseQueues)
		{
			// 取り出してから実行する : 実行中に積み直されてもロックが二重にならない
			std::vector<std::function<void()>> _funcs = {};
			{
				std::lock_guard<std::mutex> _lock(m_releaseQueueMutex);
				_funcs.swap(_releaseQueue);
			}
			for (auto& _func : _funcs)
			{
				_func();
			}
		}

		// バックバッファのRTVを返す。
		// ディスクリプタヒープを捨てるより前でないとビューが残る
		m_upGraphicsEngine->ReleaseBackBuffer();

		// ディスクリプタヒープ解放。
		// ビューを預けていたものが全部片付いたこの位置が最後になる
		m_upGraphicsEngine->ReleaseDescriptorHeap();

		// コマンドキュー・フレーム同期・デバイスの解放。
		// 他のD3Dオブジェクトはすべてデバイスの子なので一番最後。残っているものはここで報告される
		m_upGraphicsEngine->ReleaseDevice();
		m_upGraphicsEngine.reset();

		// その他の解放
		m_upTimeManager->Release();
		m_upWindow->Release();

		// D3D のデバッグレイヤーがあるときは、解放し忘れを報告する(一番最後に呼ぶ)
		if (m_buildConfig.isD3DDebugLayer)
		{
			ComPtr<IDXGIDebug1> _debug;
			if (SUCCEEDED(DXGIGetDebugInterface1(0, IID_PPV_ARGS(&_debug))))
			{
				_debug->ReportLiveObjects(
					DXGI_DEBUG_ALL,
					DXGI_DEBUG_RLO_DETAIL
				);
			}
		}
	}

	bool MainEngine::BeginFrame()
	{
		// フレームが進んだ : 見張り役へ知らせる
		if (m_upHangWatchdog)
		{
			m_upHangWatchdog->Heartbeat();
			Time::HangWatchdog::MarkPhase("MainEngine::BeginFrame");
		}

		// フレーム開始
		m_upTimeManager->BeginFrame();

		// メッセージ処理
		if (!m_upWindow->ProcessMessage())
		{
			// メインループを抜ける : 終了処理で止まって見えるのは正常なので見張りを切る
			if (m_upHangWatchdog) m_upHangWatchdog->SetEnabled(false);
			return false;
		}

		// ゲーム側から終了を頼まれていれば、ここでメインループを抜ける
		if (m_isQuitReserved)
		{
			if (m_upHangWatchdog) m_upHangWatchdog->SetEnabled(false);
			return false;
		}

		// タイトルにFPSを表示するかどうか
		const auto& _winConfig = m_upWindow->GetConfig();
		if (_winConfig.isTitleFPS)
		{
			std::string _titleName = _winConfig.windowTitle;
			_titleName += std::string(": FPS = ") + std::to_string(m_upTimeManager->GetNowFPS());
			_titleName += std::string(": DELTATIME = ") + std::to_string(m_upTimeManager->GetDeltaTime());
			m_upWindow->ChangeTitle(_titleName);
		}

		// 入力更新
		m_upInputManager->Update();

		// オーディオ更新
		// 鳴り終わったワンショットの回収とデバイスロスト復帰を行うため、
		// 音を鳴らしていなくても毎フレーム呼ぶ必要がある
		m_upAudioManager->Update();

		m_upGraphicsEngine->RefParticleManager()->BeginFrame(m_upTimeManager->GetDeltaTime());	// パーティクルデータの更新

		m_upResourceManager->RefAssetDatabase().Update();

		// 起動設定のうち、すぐ効く項目へ設定画面の直しを写す
		m_buildConfig.ApplyLiveValues(m_editBuildConfig);
		m_upHitchMonitor->SetEnabled(m_buildConfig.isHitchLog);

		return true;
	}

	EFPSRate MainEngine::GetFPSRate() const
	{
		if (m_opUserFPSRate) return m_opUserFPSRate.value();
		return m_upTimeManager->GetConfig().fpsRate;
	}

	void MainEngine::EndFrame()
	{
		// フレーム終了 : ここまでが処理の時間(この後は FPS 制限の待ち)
		m_upHitchMonitor->MarkWorkEnd();
		m_upTimeManager->EndFrame(GetFPSRate());

		// スレッドごとの稼働時間を1フレームぶん締める。
		// FPS制限の待ちまで含めた位置で区切るので、フレーム時間とずれない
		if (m_upJobSystem)
		{
			if (auto* _pThreadProfiler = m_upJobSystem->RefThreadProfiler())
			{
				_pThreadProfiler->EndFrame();
			}
		}

		// 60FPS を割っていたら、このフレームに起きたことを書き出す。
		// 読み込み中(ロード画面)に割るのは分かっているので数えるだけにする
		{
			Scene::BaseScene* _pScene = m_upSceneManager ? m_upSceneManager->RefCurrentTopScene() : nullptr;
			const bool _isLoading = m_upSceneManager && (m_upSceneManager->IsLoading() || m_upSceneManager->IsLoadingScreenVisible());
			m_upHitchMonitor->EndFrame(_pScene ? _pScene->GetFileName() : std::string(), _isLoading);
		}
	}

	void MainEngine::BeginDraw()
	{
		// エディターの更新を入れる。ゲームの時間を止めていても操作できるよう、倍率を掛ける前の値で回す
		if (m_pDevTool) m_pDevTool->Update(GetUnscaledDeltaTime());

		// 描画開始 : ここでフレームインデックスが更新され、そのフレームのGPU完了を待機する
		{
			ENGINE_PROFILE_SCOPE("GraphicsBeginFrame");
			Time::HangWatchdog::MarkPhase("MainEngine::BeginDraw GPU のフレーム待ち");
			m_upGraphicsEngine->BeginFrame();
			Time::HangWatchdog::MarkPhase("MainEngine::BeginDraw GPU のフレーム待ち 済み");
		}

		// 今から使うフレームに登録されているファンクションを実行して空にする
		// BeginFrameの待機を終えた後に実行することで、このインデックスを前回使ったフレームの
		// GPU作業が完了していることが保証される
		UINT _currentFrameIdx = m_upGraphicsEngine->RefRenderDevice()->GetCurrentFrameIndex();
		{
			// 取り出してから実行する : 実行中に積み直されてもロックが二重にならない
			std::vector<std::function<void()>> _funcs = {};
			{
				std::lock_guard<std::mutex> _lock(m_releaseQueueMutex);
				_funcs.swap(m_releaseQueues[_currentFrameIdx]);
			}
			for (auto& _func : _funcs)
			{
				_func();
			}
		}

		// レイワールドインスタンスのクリア
		m_upGraphicsEngine->RefRayEngine()->EndFrame();
	}

	void MainEngine::EndDraw()
	{
		{
			ENGINE_PROFILE_SCOPE("EditorPhase");

			// ゲームモード以外の処理
			if (m_pDevTool && m_appMode != EAppMode::Game)
			{
				auto* _pCmdList = m_upGraphicsEngine->RefRenderDevice()->AcquireDirectCommandList();
				auto* _pHeapManager = m_upGraphicsEngine->RefDescriptorHeapManager();
				const auto* _pBackBuffer = m_upGraphicsEngine->GetBackBuffer();

				// ディスクリプタヒープをセット
				ID3D12DescriptorHeap* _heaps[] = {
						_pHeapManager->GetImGuiHeap()
				};
				_pCmdList->SetDescriptorHeaps(std::size(_heaps), _heaps);

				// 現在のフレームのレンダーターゲットビューのディスクリプタヒープの開始アドレスを取得
				auto _cpuHandle = _pHeapManager->GetCPU(
					_pBackBuffer->GetBackBuffer().GetRTV()
				);

				// レンダーターゲットを設定
				_pCmdList->OMSetRenderTargets(
					1,
					&_cpuHandle,
					FALSE,
					nullptr
				);

				// 新しいリストにビューポートとシザー矩形もセットする
				// ビューポートとシザー矩形を設定
				_pCmdList->RSSetViewports(1, &_pBackBuffer->GetViewport());
				_pCmdList->RSSetScissorRects(1, &_pBackBuffer->GetScissorRect());

				// エディター描画
				m_pDevTool->Draw(_pCmdList);
				m_upGraphicsEngine->RefRenderDevice()->SubmitDirectCommandList(_pCmdList);
			}

			Time::HangWatchdog::MarkPhase("MainEngine::EndDraw GraphicsEngine::EndFrame");
			m_upGraphicsEngine->EndFrame();
		}	// EditorPhase

		{
			ENGINE_PROFILE_SCOPE("EndFramePhase");

			// 描画終了 : バックバッファを表示できる状態へ落として画面を切り替える
			Time::HangWatchdog::MarkPhase("MainEngine::EndDraw Present");
			m_upGraphicsEngine->Present(GetFPSRate() == EFPSRate::VSync);
			Time::HangWatchdog::MarkPhase("MainEngine::EndDraw Present 済み");
		}
	}

	UINT MainEngine::GetFPS() const
	{
		return m_upTimeManager->GetNowFPS();
	}

	float MainEngine::GetDeltaTime() const
	{
		return m_upTimeManager->GetDeltaTime();
	}

	float MainEngine::GetUnscaledDeltaTime() const
	{
		return m_upTimeManager->GetUnscaledDeltaTime();
	}

	void MainEngine::SetTimeScale(float a_scale)
	{
		m_upTimeManager->SetTimeScale(a_scale);
	}

	float MainEngine::GetTimeScale() const
	{
		return m_upTimeManager->GetTimeScale();
	}

	void MainEngine::ReserveFrameStep()
	{
		m_upTimeManager->ReserveFrameStep();
	}

	//======================================================================================
	// アプリのモード切り替え
	//--------------------------------------------------------------------------------------
	// 切り替えを跨いで入力を持ち越さない。押しっぱなしのキーやマウスの移動量が残ると、
	//   ゲーム側 : 切り替え前の移動入力のままプレイヤーが走り出す
	//   エディタ側: 右クリック押しっぱなし扱いでフリーカメラが回りっぱなしになる
	// といった形で出る。どちらも「切り替えた瞬間に一度捨てる」だけで断てる。
	//======================================================================================
	void MainEngine::ChangeMode(EAppMode a_mode)
	{
		// 同じモードを指定し続けても毎フレーム入力を捨てないようにする
		// (モード切替はキーを押している間ずっと呼ばれる作りのため)
		if (m_appMode == a_mode) return;

		m_appMode = a_mode;

		if (m_pDevTool) m_pDevTool->ResetInput();
		m_upInputManager->ResetInput();
	}
	void MainEngine::ExecuteDrawCmd()
	{
		// 開発ツールが見せたいカメラ(エフェクトの確認・エディターのフリーカメラ)があれば割り込ませる。
		// 実際の上書きは GraphicsEngine::Execute() 内、ECS側のカメラ設定が終わった後
		DevTool::CameraOverride _camOverride = {};
		if (m_pDevTool && m_pDevTool->TryGetCameraOverride(m_appMode, _camOverride))
		{
			m_upGraphicsEngine->RefSceneView()->SetCameraOverride(
				_camOverride.worldMat, _camOverride.projMat, _camOverride.isCullByGameCamera);
		}
		// 割り込みが無ければECSのカメラをそのまま使う
		else
		{
			m_upGraphicsEngine->RefSceneView()->ClearCameraOverride();
		}

		m_upGraphicsEngine->Execute();
	}
	const Window::NativeWindow* MainEngine::GetNativeWindow() const
	{
		return m_upWindow.get();
	}
	Window::NativeWindow* MainEngine::RefNativeWindow()
	{
		return m_upWindow.get();
	}
	Graphics::GraphicsEngine* MainEngine::RefGraphicsEngine()
	{
		return m_upGraphicsEngine.get();
	}
	Thread::JobSystem* MainEngine::RefJobSystem()
	{
		return m_upJobSystem.get();
	}
	//======================================================================================
	// アプリ寿命のサービス一式を組む
	//
	// 中身はすべて MainEngine か、その持ち物(GraphicsEngine など)が持っている実体。
	// ワールドを作るたびに組まず、ここに正本を1つ持つ(エディターからも同じものを見るため)
	//======================================================================================
	void MainEngine::BuildEngineServices()
	{
		if (!m_upEngineServices) m_upEngineServices = std::make_unique<Engine::EngineServices>();

		auto& _resourceManager = *m_upResourceManager;

		Engine::EngineServices& _services = *m_upEngineServices;
		_services.pMainEngine		= this;
		_services.pResourceManager	= &_resourceManager;
		_services.pGraphicsEngine	= m_upGraphicsEngine.get();
		_services.pAssetDatabase	= &_resourceManager.RefAssetDatabase();
		_services.pInputManager		= m_upInputManager.get();
		_services.pRayEngine		= m_upGraphicsEngine ? m_upGraphicsEngine->RefRayEngine() : nullptr;
		_services.pAudioManager		= m_upAudioManager.get();
		_services.pJobSystem		= m_upJobSystem.get();
		_services.pPhysicsEngine	= m_upPhysicsEngine.get();
		_services.pConfigRegistry	= m_upConfigRegistry.get();
		_services.pDebugDraw		= m_upGraphicsEngine ? m_upGraphicsEngine->RefDebugDraw() : nullptr;
		_services.pObjectRegistry	= m_upObjectRegistry.get();
		_services.pSceneManager		= m_upSceneManager.get();
	}

	void MainEngine::ReserveRelease(std::function<void()> a_releaseFunc)
	{
		// グラフィックスエンジンが無い(起動前・終了後)ときは、どの枠でもよいので先頭へ積む
		const UINT _frameIdx = m_upGraphicsEngine ? m_upGraphicsEngine->RefRenderDevice()->GetCurrentFrameIndex() : 0;

		std::lock_guard<std::mutex> _lock(m_releaseQueueMutex);
		m_releaseQueues[_frameIdx].push_back(std::move(a_releaseFunc));
	}
	void MainEngine::LogBuildConfig() const
	{
		const auto _preset = m_buildConfig.FindMatchingPreset();
		ENGINE_LOG("[Config] 起動設定 : %s", _preset ? Config::GetBuildPresetName(*_preset) : "プリセットと違う組み合わせ");

		for (const auto& _item : Config::GetBuildConfigItems())
		{
			ENGINE_LOG("[Config]   %s : %s", _item.label, (m_buildConfig.*_item.pValue) ? "ON" : "OFF");
		}
	}

	void MainEngine::InitializeAssetDatabase()
	{
		// 持ち主はリソースマネージャー
		auto& _assetDB = m_upResourceManager->RefAssetDatabase();

		_assetDB.Init(
			"Asset/",							// クロールフォルダ指定(メタファイルの拡張子は AssetMetaIO::META_EXTENSION)
			m_buildConfig.isWatchAssetFolder	// 起動中の変更を監視するか
		);
		
		// 扱う種別と拡張子は種別の表(Engine/Resource/Common/AssetType.h の ASSET_TYPE_INFOS)が持つ

		// 全アセットに一括でメタファイル作成
		// すでにあれば無視
		_assetDB.CreateMetaFileForAllAssets();

		// ランタイムデータ作成
		_assetDB.CreateRuntimeData();
	}
}