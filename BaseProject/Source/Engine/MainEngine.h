#pragma once

#include "Engine/Config/BuildConfig.h"

namespace Engine { struct EngineServices; }

namespace Engine::DevTool
{
	class IDevTool;
}

namespace Engine
{
	// 前方宣言
	namespace Window
	{
		class NativeWindow;
	}
	namespace Time
	{
		class TimeManager;
		class HitchMonitor;
		class HangWatchdog;
	}
	namespace Graphics
	{
		class GraphicsEngine;
		class RenderContext;
	}

	namespace Thread
	{
		class JobSystem;
	}

	namespace Physics
	{
		class PhysicsEngine;
	}

	namespace Resource
	{
		class ResourceManager;
	}

	namespace ECS
	{
		class ECSEngine;
	}

	namespace GameObject
	{
		class ObjectMetaRegistry;
	}

	namespace Config
	{
		class ConfigRegistry;
	}

	namespace Input
	{
		class InputManager;
	}

	namespace Audio
	{
		class AudioManager;
	}

	namespace Scene
	{
		class SceneManager;
	}

	/// <summary>
	/// エンジンの基盤となるクラス
	/// APPなどから触れる際にはここを経由する、サービスを取得する必要がある
	/// </summary>
	class MainEngine
	{
	public:

		//-------------------------------------------------------------------------------------------------------------------------------
		// 必ず呼び出される必要があるもの
		//-------------------------------------------------------------------------------------------------------------------------------

		/// <summary>
		/// 初期化 : アプリケーションより先に初期化させる
		/// </summary>
		void Init();

		/// <summary>
		/// 解放 : アプリケーション終了時に呼び出す必要がある
		/// </summary>
		void Release();

		/// <summary>
		/// フレーム開始
		/// ゲームケーションループの初めに呼び出される必要がある
		/// </summary>
		/// <returns>ゲームループをブレイクさせる真偽判定</returns>
		bool BeginFrame();

		/// <summary>
		/// ゲームループ終了時に呼び出す
		/// FPS制限系はここ
		/// </summary>
		void EndFrame();

		/// <summary>
		/// 描画開始のためGPU準備
		/// </summary>
		void BeginDraw();

		/// <summary>
		/// エディターの描画とバックバッファへのプレゼント
		/// </summary>
		void EndDraw();

		//-------------------------------------------------------------------------------------------------------------------------------
		// 基盤系
		//-------------------------------------------------------------------------------------------------------------------------------
		
		/// <summary> ジョブシステム参照 </summary>
		Thread::JobSystem* RefJobSystem();

		/// <summary> リソースマネージャー(アセットデータベースもこの中)参照 </summary>
		Resource::ResourceManager* RefResourceManager() { return m_upResourceManager.get(); }

		/// <summary>入力</summary>
		Input::InputManager* RefInputManager() { return m_upInputManager.get(); }

		/// <summary>オーディオ</summary>
		Audio::AudioManager* RefAudioManager() { return m_upAudioManager.get(); }

		/// <summary>シーンの積み替え。解放(Release)はアプリ側が、ゲームより先に呼ぶ</summary>
		Scene::SceneManager* RefSceneManager() { return m_upSceneManager.get(); }

		//----------------------------------------------------------------------------
		// アプリ寿命のサービス一式(正本)
		//
		// ワールドはこれを写して持ち、エディターはこのポインタを持つ。
		// 中身が揃うのは Init() の途中(グラフィックスエンジンの初期化の後)から
		//----------------------------------------------------------------------------
		const Engine::EngineServices& GetEngineServices() const { return *m_upEngineServices; }
		Engine::EngineServices* RefEngineServices() { return m_upEngineServices.get(); }

		/// <summary>ECS のアプリで1つのもの。シーンごとのワールドはここから作る</summary>
		ECS::ECSEngine* RefECSEngine() { return m_upECSEngine.get(); }

		/// <summary>
		/// 起動設定を取得
		/// 
		/// 現在の変更されている値が入ったものを返す
		/// 次の起動から適応される
		/// オプション画面で直した値は毎フレーム移されるため使う側は気にしない
		/// </summary>
		const Config::BuildConfig& GetBuildConfig() const { return m_buildConfig; }

		/// <summary>
		/// 遅延解放
		/// GPUの解放後フレームを跨いで解放したいものをstd::sharedptrに入れて解放する
		/// GPUの解放後に処理したいものを入れて解放されたら処理を呼ぶ
		/// </summary>
		void ReserveRelease(std::function<void()> a_releaseFunc);

		//-------------------------------------------------------------------------------------------------------------------------------
		// 描画系
		//-------------------------------------------------------------------------------------------------------------------------------

		/// <summary> GPUに描画命令を出す </summary>
		void ExecuteDrawCmd();

		/// <summary> グラフィックスエンジンアクセス </summary>
		Graphics::GraphicsEngine* RefGraphicsEngine();

		//-------------------------------------------------------------------------------------------------------------------------------
		// 時間系
		//-------------------------------------------------------------------------------------------------------------------------------

		/// <summary> FPS取得 </summary>
		UINT GetFPS() const;

		/// <summary> 時間の倍率を掛けた後 : ゲーム側ではこちらを使用する </summary>
		float GetDeltaTime() const;

		/// <summary> 倍率を掛ける前 : エディターなど、止めても動かすもの </summary>
		float GetUnscaledDeltaTime() const;

		/// <summary> 時間の倍率(1 で等倍、0 で止める)とコマ送り。反映は次のフレームの頭から </summary>
		void SetTimeScale(float a_scale);

		/// <summary> 時間の倍率取得 </summary>
		float GetTimeScale() const;

		/// <summary> 1フレームだけ進める : ステップ進行 </summary>
		void ReserveFrameStep();

		/// <summary> ゲーム側からFPS上限の指定があった際の FPS の上限 </summary>
		void SetFPSRate(std::optional<EFPSRate> a_opFPSRate) { m_opUserFPSRate = a_opFPSRate; }

		/// <summary> FPS上限の取得 </summary>
		EFPSRate GetFPSRate() const;

		//-------------------------------------------------------------------------------------------------------------------------------
		// アプリケーション系
		//-------------------------------------------------------------------------------------------------------------------------------

		/// <summary> アプリケーションモードの変更 : ゲーム、エディターなど </summary>
		void ChangeMode(EAppMode a_mode);

		/// <summary> アプリケーションモードの取得 </summary>
		EAppMode GetMode() const { return m_appMode; }

		/// <summary> 
		/// アプリの終了を予約する 
		/// 次のフレームの頭(BeginFrame)でメインループを抜ける 
		/// </summary>
		void ReserveQuit() { m_isQuitReserved = true; }

		/// <summary> アプリケーションウィンドウを参照 : const </summary>
		const Window::NativeWindow* GetNativeWindow() const;

		/// <summary> アプリケーションウィンドウを参照 </summary>
		Window::NativeWindow* RefNativeWindow();

		//-------------------------------------------------------------------------------------------------------------------------------
		// エディター系
		//-------------------------------------------------------------------------------------------------------------------------------

		/// <summary>
		/// 開発ツール(エディター)の差し込み
		/// 最上位(main.cpp)が Init より前に渡す。借り物 
		/// </summary>
		/// <param name="a_pDevTool">IDevToolを継承したエディター</param>
		void SetDevTool(DevTool::IDevTool* a_pDevTool) { m_pDevTool = a_pDevTool; }

		/// <summary>
		/// エディターの取得
		/// 差し込まれていなければnullptrなのでツールに依存しないように書く
		/// </summary>
		DevTool::IDevTool* RefDevTool() { return m_pDevTool; }

	private:

		//----------------------------------------------------------------------------------
		// 初期化の段(Init が上から順に呼ぶ)。false なら起動を止める
		//----------------------------------------------------------------------------------
		void InitConfig();
		bool InitPlatform();
		bool InitGraphicsDevice();
		void InitCoreSystems();
		bool InitGraphics(Graphics::D3D12::GraphicsCommandList* a_pCmdList);
		bool InitDevTool();
		void InitHangWatchdog();

		// アセットマネージャーの初期化
		void InitializeAssetDatabase();

		// 起動設定をログへ出す(どの項目が効いているか)
		void LogBuildConfig() const;

		// アプリ寿命のサービス一式を組む : 載せる実体が揃ってから呼ぶ
		void BuildEngineServices();

	private:

		// クラス
		//
		// リソースマネージャーは先頭に置く : メンバは宣言の逆順に壊れるので、これが最後になる。
		// 後ろのメンバが壊れるときにハンドルや読み込みの場に触っても、まだ生きている
		std::unique_ptr<Resource::ResourceManager> m_upResourceManager = nullptr;		// リソース(とアセットデータベース)の持ち主

		// エンジン設定の読み書き : 何よりも先に読む(起動設定やウィンドウの大きさがここで決まる)。
		// 値は持ち主が持ち、ここは登録された設定を読み書きするだけ
		std::unique_ptr<Config::ConfigRegistry> m_upConfigRegistry = nullptr;

		// 入力 : ウィンドウのフォーカス通知を受けるので、ウィンドウより前に作る
		std::unique_ptr<Input::InputManager> m_upInputManager = nullptr;

		// オーディオ : 再生中のインスタンスが Handle<Sound> を持っているので、
		// リソースマネージャーより後ろに置き、先に壊れるようにする
		std::unique_ptr<Audio::AudioManager> m_upAudioManager = nullptr;

		// ECS : ワールドの解放(解放フックの呼び出し)で型情報を引くので、
		// ワールドを持つどのメンバよりも後に壊れるよう、リソースマネージャーの次に置く
		std::unique_ptr<ECS::ECSEngine> m_upECSEngine = nullptr;

		// ECS外オブジェクトのクラス情報 : コンポーネントの型情報と同じく、シーンより後に壊れる位置に置く
		std::unique_ptr<GameObject::ObjectMetaRegistry> m_upObjectRegistry = nullptr;

		// シーン(ワールドを持つ)。上の型情報より後ろに置き、先に壊れるようにする
		std::unique_ptr<Scene::SceneManager> m_upSceneManager = nullptr;
		std::unique_ptr<Window::NativeWindow> m_upWindow = nullptr;						// ウィンドウクラス
		std::unique_ptr<Time::TimeManager> m_upTimeManager = nullptr;					// 時間管理クラス
		std::unique_ptr<Time::HitchMonitor> m_upHitchMonitor = nullptr;				// 60FPS を割ったフレームの記録
		std::unique_ptr<Time::HangWatchdog> m_upHangWatchdog = nullptr;				// メインスレッドが止まったときの記録(フリーズの原因探し)
		std::unique_ptr<Graphics::GraphicsEngine> m_upGraphicsEngine = nullptr;			// 描画周りの管理クラス(パーティクル・レイトレもこの中)
		std::unique_ptr<Thread::JobSystem> m_upJobSystem = nullptr;						// ジョブシステム
		std::unique_ptr<Physics::PhysicsEngine> m_upPhysicsEngine = nullptr;			// Jolt 全体(シーンごとの空間は PhysicsWorld)
		std::unique_ptr<Engine::EngineServices> m_upEngineServices = nullptr;				// アプリ寿命のサービス一式(正本)

		// エンジン設定
		DevTool::IDevTool* m_pDevTool = nullptr;								// 開発ツール(借り物。無くてもよい)
		EAppMode m_appMode = EAppMode::Editor;								// アプリケーションのモード

		// プレイヤーが選んだ FPS の上限(未選択なら作り手の値)
		std::optional<EFPSRate> m_opUserFPSRate = std::nullopt;

		// 終了の予約(ReserveQuit)。次のフレームの頭でメインループを抜ける
		bool m_isQuitReserved = false;
		Config::BuildConfig m_buildConfig = {};			// 起動設定(今効いている値)
		Config::BuildConfig m_editBuildConfig = {};		// 起動設定(設定画面で直した値。保存されるのはこちら)

		// フレーム分のごみ箱を用意する。
		// 積むのはメインスレッドとは限らない(ワーカーでビルド中のリソースが壊れたときなど)ので、
		// 触るときは必ずロックを取る
		std::vector<std::function<void()>> m_releaseQueues[CPU_FRAME_COUNT];
		std::mutex m_releaseQueueMutex;

	// シングルトン
	private:

		// コンストラクタ・デストラクタ
		MainEngine();
		~MainEngine();
		NON_COPYABLE_NON_MOVABLE(MainEngine);

	public:

		static MainEngine& Instance()
		{
			static MainEngine _instance = {};
			return _instance;
		}

	};
}
