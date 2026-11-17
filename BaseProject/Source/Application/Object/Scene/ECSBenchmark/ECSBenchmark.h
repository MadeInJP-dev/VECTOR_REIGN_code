#pragma once

#include "Engine/GameObject/BaseObject/BaseObject.h"

namespace Engine::Graphics { class DrawSubmitter; }

namespace App::Object
{
	//======================================================================================
	// ECS の負荷テスト(魚群)
	//
	// 四角いモデルの魚を群れ(ボイド)で泳がせ、匹数を段階的に増やしながら
	// 「何匹まで 60FPS を保てるか」と、そのときのシステムごとの時間を測る。
	// 面接などで ECS の性能を数字で答えるためのもの(TestECS シーンに置く)。
	//
	// ・魚の動きはゲーム本編と同じシステムがそのまま動かす(今の構成のままの数字にするため)。
	//     BoidSnapshotSystem   : 群れごとに全員の位置と速度を写す(メインスレッド)
	//     BoidSteeringSystem   : 分離・整列・結合・目標への追従から速度を作る(Job。群れの中は総当たり)
	//     FollowLeaderSystem   : 群れの目標地点をリーダーの位置へ(Job)
	//     PositionIntegrationSystem / AlignToVelocitySystem / CalcMatrixSystem / ModelDrawSystem
	//   ここが書くのは、群れのリーダー(目標地点になる空のエンティティ)の位置だけ。
	// ・魚は1体ずつ World::CreateEntity で作る(システムの反復の外 = GameObject の更新なので即時でよい)。
	//   ボイドは群れ(小隊)の中を総当たりで探すので、1群の匹数(m_fishPerSchool)を固定し、群れの数で増やす。
	// ・1段ごとに : 足す → 動き出すまで待つ → 慣らし → 計測(プロファイラの記録を捨ててから)。
	//   平均のフレーム時間が m_stopFrameMs を超えた段で打ち切る。
	// ・計測の後に、時間の内訳を別に測る(内訳の計測そのものが重さを足すので、上の数字とは分ける)。
	//     描画の積み込み(DrawSubmitter::SubmitModel)の区間ごとの時間 : SubmitTiming(__rdtsc の積算)
	//     1フレームに1回の処理(並べ替え・アップロード・コマンドの記録・GPU 待ち) : ENGINE_PROFILE_SCOPE の受け口
	// ・結果は作業ディレクトリの ECSBenchmarkReport.txt へ書く(起動のたびに作り直す)。
	//   フレーム時間は FPS の上限(EngineData の fpsRate)で頭打ちになるので、
	//   余力は ECS の合計時間の列で見る。
	// ・出した魚とリーダーには TransientTag を付ける(シーンの保存に入れない)。
	//======================================================================================
	class ECSBenchmark final : public Engine::GameObject::BaseObject
	{
	public:

		ECSBenchmark();
		~ECSBenchmark() override;

		/// <summary>
		/// 更新処理 : 段を進め、リーダーを動かし、フレーム時間を積む
		/// </summary>
		void Update(Engine::GameObject::ObjectContext& a_context) override;

		/// <summary>
		/// 解放 : 途中で抜けても、それまでの結果を書き出す
		/// </summary>
		void Release(Engine::GameObject::ObjectContext& a_context) override;

		/// <summary>
		/// アーカイブ : 測り方の設定だけを保存する
		/// </summary>
		void Archive(Engine::Persistence::Archive& a_ar, Engine::GameObject::ObjectContext& a_context) override;

		//=======================================================================
		// エディター用
		//=======================================================================

		// ヒエラルキー/インスペクター表示名
		const char* GetEditorName() const override { return "ECSBenchmark"; }

		/// <summary>
		/// インスペクター : 測り方の設定と、今の段・結果
		/// </summary>
		void DrawInspector(Engine::GameObject::ObjectContext& a_context) override;

	private:

		// 進み具合
		enum class EState : int
		{
			Wait,		// 始める前の待ち(シーンが落ち着くまで)
			Spawn,		// 次の段の匹数まで足す
			Settle,		// 全員が動き出すまで待ち、慣らす
			Measure,	// 計測
			Breakdown,	// 内訳の計測(区間ごとの時間を数えながら)
			Done,		// 終わり
		};

		// システム1つぶんの結果(1フレームあたり)
		struct TaskResult
		{
			double	ms = 0.0;		// Job は全ワーカーの CPU 時間の合計
			bool	isJob = false;
		};

		// 1段ぶんの結果
		struct StageResult
		{
			uint32_t	fishNum = 0;
			uint32_t	schoolNum = 0;
			uint32_t	entityNum = 0;		// ワールド全体の生存数
			size_t		chunkNum = 0;		// 使用中のチャンク数
			double		spawnMs = 0.0;		// この段で足した分を作る時間
			uint32_t	spawnNum = 0;		// この段で足した数
			uint64_t	frameNum = 0;
			double		avgFrameMs = 0.0;	// フレームの間隔(描画・待ちを含む)
			double		maxFrameMs = 0.0;
			double		ecsMs = 0.0;		// ECS の全フェーズの実時間(Job の待ちを含む)
			double		simMs = 0.0;		// うち PreUpdate〜PostUpdate(シミュレーション)
			double		drawMs = 0.0;		// うち Draw(描画への積み込み)
			std::vector<TaskResult> taskVec = {};	// BENCH_TASK_NAMES と同じ並び

			// 内訳(Breakdown で測る。1フレームあたり ms)
			uint64_t	breakdownFrameNum = 0;
			double		modelDrawTimedMs = 0.0;		// 区間を数えながらの ModelDrawSystem(数える重さが乗る)
			std::vector<double> submitSectionMsVec = {};	// ESubmitSection の並び
			double		submitItemNum = 0.0;		// 1フレームに積んだ描画アイテムの数
			std::vector<double> scopeMsVec = {};	// BREAKDOWN_SCOPE_NAMES と同じ並び
		};

		// 区間計測(ENGINE_PROFILE_SCOPE)の受け口に溜める値。ワーカーからも来るので鍵を掛ける
		struct ScopeCollector
		{
			std::mutex mutex = {};
			std::unordered_map<std::string, double> msMap = {};	// 名前ごとの合計
		};

		/// <summary>
		/// 状態ごとの処理
		/// </summary>
		void UpdateWait(Engine::GameObject::ObjectContext& a_context);
		void UpdateSpawn(Engine::GameObject::ObjectContext& a_context);
		void UpdateSettle(Engine::GameObject::ObjectContext& a_context);
		void UpdateMeasure(Engine::GameObject::ObjectContext& a_context);
		void UpdateBreakdown(Engine::GameObject::ObjectContext& a_context);

		/// <summary>
		/// 内訳の計測を始める : 積み込みの区間の計測を有効にし、区間計測の受け口を差し込む
		/// </summary>
		void BeginBreakdown(Engine::GameObject::ObjectContext& a_context);

		/// <summary>
		/// 内訳の計測を締め、最後の段の結果へ書き足す
		/// </summary>
		void FinishBreakdown(Engine::GameObject::ObjectContext& a_context);

		/// <summary>
		/// 差し込んだ受け口と積み込みの計測を元へ戻す(差し込んでいなければ何もしない)
		/// </summary>
		void RestoreProfileHooks(const Engine::GameObject::ObjectContext* a_pContext);

		/// <summary>
		/// 段を終えた後 : 打ち切るか次の段へ進むかを決める
		/// </summary>
		void AdvanceStage(Engine::GameObject::ObjectContext& a_context);

		/// <summary>
		/// 群れを1つ足す(リーダー1体と魚 a_fishNum 匹)。反復の外から呼ぶこと
		/// </summary>
		void AddSchool(Engine::ECS::World& a_world, uint32_t a_fishNum);

		/// <summary>
		/// リーダー(群れの目標地点)をリサージュ曲線で動かす
		/// </summary>
		void MoveLeaders(Engine::ECS::World& a_world, float a_dt);

		/// <summary>
		/// 計測を締め、プロファイラの記録から段の結果を作る
		/// </summary>
		void FinishMeasure(Engine::GameObject::ObjectContext& a_context);

		/// <summary>
		/// 次の段の匹数。もう無ければ 0
		/// </summary>
		uint32_t GetNextStageFishNum() const;

		/// <summary>
		/// 結果を ECSBenchmarkReport.txt へ書き出す(全段ぶんを書き直す)
		/// </summary>
		void WriteReport(const Engine::GameObject::ObjectContext& a_context);

	private:

		//-------------------------------------------------------------------
		// 設定(保存される)
		//-------------------------------------------------------------------
		Core::GUID m_fishModelGUID = Core::DEFAULT_GUID;	// 魚のモデル(四角形)

		int   m_fishPerSchool = 100;		// 1群の匹数(群れの中は総当たりなので、ここで1匹あたりの重さが決まる)
		int   m_maxFishNum    = 95000;		// 匹数の上限(エンティティの上限 100000 からシーンのぶんを引いた値)
		float m_stopFrameMs   = 50.0f;		// 平均のフレーム時間がこれを超えた段で打ち切る
		float m_startDelaySec = 2.0f;		// 始める前の待ち(シーンの読み込み直後の揺れを避ける)
		float m_warmupSec     = 1.0f;		// 動き出してから計測を始めるまでの慣らし
		float m_measureSec    = 3.0f;		// 1段の計測の長さ
		float m_breakdownSec  = 2.0f;		// 内訳の計測の長さ(0 なら測らない)
		bool  m_isQuitOnFinish = false;		// 終わったらアプリを閉じる(画面なしで回すとき用)

		// 泳ぐ範囲と魚
		float m_areaRadius = 60.0f;			// リーダーが動く範囲の半径(m)。高さはこの 0.3 倍
		float m_spawnRadius = 6.0f;			// 魚をリーダーのまわりへばらまく半径(m)
		float m_fishScale = 0.25f;			// 魚の大きさ(Cube は 2m 角なので 0.25 で 0.5m)
		float m_fishSpeed = 10.0f;			// 魚の最高速度(m/秒)
		float m_leaderSpeed = 0.15f;		// リーダーの進む速さ(リサージュの位相/秒)

		//-------------------------------------------------------------------
		// 状態(保存しない)
		//-------------------------------------------------------------------
		EState   m_state = EState::Wait;
		float    m_stateTime = 0.0f;			// 今の状態に入ってからの秒数
		uint32_t m_stageIndex = 0;				// 今の段
		uint32_t m_fishNum = 0;					// 出した魚の数
		uint32_t m_stageSpawnNum = 0;			// この段で足した数
		double   m_stageSpawnMs = 0.0;			// この段で足すのに掛かった時間
		uint32_t m_randomState = 0x12345678u;	// 乱数(段ごとに同じ並びになるよう固定の種)

		// 群れのリーダー(目標地点)。位置はリサージュの位相で決める
		struct School
		{
			Engine::ECS::Entity leader = Engine::ECS::Limits::INVALID_ENTITY;
			Math::Vector3 phase = {};		// 軸ごとの位相
			Math::Vector3 freq = {};		// 軸ごとの周波数
		};
		std::vector<School> m_schoolVec = {};
		float m_leaderTime = 0.0f;

		// 計測中のフレーム時間
		std::chrono::steady_clock::time_point m_lastUpdateTime = {};
		bool   m_hasLastUpdateTime = false;
		double m_frameMsSum = 0.0;
		double m_frameMsMax = 0.0;
		uint64_t m_frameCount = 0;

		// 内訳の計測
		std::shared_ptr<ScopeCollector> m_spScopeCollector = nullptr;	// 受け口のラムダも持つ(先に消えても困らないように)
		Core::Debug::ProfileCallback m_prevProfileCallback = nullptr;	// 差し込む前の受け口(エディターのもの)
		bool m_isProfileHooked = false;
		Engine::Graphics::DrawSubmitter* m_pHookedSubmitter = nullptr;	// 計測を有効にした積み込み口
		uint64_t m_breakdownBeginTick = 0;								// 始めたときの __rdtsc(ms へ直すのに使う)
		std::chrono::steady_clock::time_point m_breakdownBeginTime = {};
		uint64_t m_breakdownFrameCount = 0;

		// 結果
		std::vector<StageResult> m_resultVec = {};
		bool m_isReportWritten = false;
	};
}
