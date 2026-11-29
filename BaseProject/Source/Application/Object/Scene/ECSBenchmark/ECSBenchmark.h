#pragma once

#include "Engine/GameObject/BaseObject/BaseObject.h"

namespace Engine::Graphics { class DrawSubmitter; }

namespace App::Object
{
	/// <summary>
	/// ECS の負荷テスト(魚群)。開発用の道具で、ゲームの流れには入らない
	///
	/// 四角いモデルの魚を空間分割のボイドで泳がせ、出す数を手で増減しながら
	/// そのときのフレーム時間とシステムごとの時間を測る。
	/// ECS の性能を数字で示すためのもの(TestECS シーンに置く)。
	///
	/// ・魚の動きはこれらのシステムが動かす。ここは魚を出し入れするだけ。
	///     BoidRegisterSpatialSystem : 全員を空間分割のグリッドへ登録する(メインスレッド)
	///     BoidSpatialSteeringSystem : まわりのセルだけを見て分離・整列・結合・境界から速度を作る(Job)
	///     PositionIntegrationSystem / AlignToVelocitySystem / CalcMatrixSystem / ModelDrawSystem
	/// ・出す数(m_targetFishNum)はインスペクターで変える。増やせば足し、減らせば新しく出したものから消す。
	///   魚は World::CreateEntity で作る(システムの反復の外 = GameObject の更新なので即時でよい)。
	///   消すのは ReserveReleaseEntity(次のフレームの頭で消える)。
	///   m_fishPerGroup 匹ずつ同じ色・同じ場所のまわりへ出す(見分けるためだけで、動きには関係しない)。
	/// ・計測はインスペクターのボタンで始める : 動き出すまで待つ → 慣らし → 計測 → 内訳の計測。
	///   計測の間は出す数を変えても反映を待つ。
	/// ・内訳の計測そのものが重さを足すので、計測の数字とは分けて測る。
	///     描画の積み込み(DrawSubmitter::SubmitModel)の区間ごとの時間 : SubmitTiming(__rdtsc の積算)
	///     1フレームに1回の処理(並べ替え・アップロード・コマンドの記録・GPU 待ち) : ENGINE_PROFILE_SCOPE の受け口
	/// ・結果は作業ディレクトリの ECSBenchmarkReport.txt へ書く(計測のたびに、起動してからの全部を書き直す)。
	///   フレーム時間は FPS の上限(EngineData の fpsRate)で頭打ちになるので、
	///   余力は ECS の合計時間の列で見る。
	/// ・出した魚には TransientTag を付ける(シーンの保存に入れない)。
	/// </summary>
	class ECSBenchmark final : public Engine::GameObject::BaseObject
	{
	public:

		ECSBenchmark();
		~ECSBenchmark() override;

		/// <summary>
		/// 更新処理 : 出す数に合わせて魚を出し入れし、計測を進める
		/// </summary>
		void Update(Engine::GameObject::ObjectContext& a_context) override;

		/// <summary>
		/// 解放 : まだ書き出していない結果があれば書き出す
		/// </summary>
		void Release(Engine::GameObject::ObjectContext& a_context) override;

		/// <summary>
		/// アーカイブ : 出す数と測り方の設定を保存する
		/// </summary>
		void Archive(Engine::Persistence::Archive& a_ar, Engine::GameObject::ObjectContext& a_context) override;

		//=======================================================================
		// エディター用
		//=======================================================================

		/// <summary>ヒエラルキー/インスペクター表示名</summary>
		const char* GetEditorName() const override { return "ECSBenchmark"; }

		/// <summary>
		/// インスペクター : 出す数の増減・計測のボタン・測り方の設定・結果
		/// </summary>
		void DrawInspector(Engine::GameObject::ObjectContext& a_context) override;

	private:

		// 計測の進み具合
		enum class EState : int
		{
			Idle,		// 計測していない(出す数の変更はこのときだけ反映する)
			Settle,		// 全員が動き出すまで待ち、慣らす
			Measure,	// 計測
			Breakdown,	// 内訳の計測(区間ごとの時間を数えながら)
		};

		// システム1つぶんの結果(1フレームあたり)
		struct TaskResult
		{
			double	ms = 0.0;		// Job は全ワーカーの CPU 時間の合計
			bool	isJob = false;
		};

		// 1回の計測の結果
		struct MeasureResult
		{
			uint32_t	fishNum = 0;
			uint32_t	entityNum = 0;		// ワールド全体の生存数
			size_t		chunkNum = 0;		// 使用中のチャンク数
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

		// 出す数に合わせて魚を足す・消す(計測していないときだけ呼ぶ)
		void ApplyTargetFishNum(Engine::ECS::World& a_world);

		// 魚を a_fishNum 匹足す。m_fishPerGroup 匹ごとに色と出す場所を変える。反復の外から呼ぶこと
		void AddFish(Engine::ECS::World& a_world, uint32_t a_fishNum);

		// 新しく出したものから a_fishNum 匹消す
		void RemoveFish(Engine::ECS::World& a_world, uint32_t a_fishNum);

		// 出せる数の上限(エンティティの上限からシーンのぶんを引いた値)
		static uint32_t GetMaxFishNum();

		// 出す数を変える(上下限に収める)
		void SetTargetFishNum(int64_t a_num);

		// 状態ごとの処理
		void UpdateSettle(Engine::GameObject::ObjectContext& a_context);
		void UpdateMeasure(Engine::GameObject::ObjectContext& a_context);
		void UpdateBreakdown(Engine::GameObject::ObjectContext& a_context);

		// 計測を始める(慣らしから)
		void BeginMeasure();

		// 内訳の計測を始める : 積み込みの区間の計測を有効にし、区間計測の受け口を差し込む
		void BeginBreakdown(Engine::GameObject::ObjectContext& a_context);

		// 内訳の計測を締め、最後の結果へ書き足す
		void FinishBreakdown(Engine::GameObject::ObjectContext& a_context);

		// 差し込んだ受け口と積み込みの計測を元へ戻す(差し込んでいなければ何もしない)
		void RestoreProfileHooks();

		// 計測を締め、プロファイラの記録から結果を作る
		void FinishMeasure(Engine::GameObject::ObjectContext& a_context);

		// 計測を終えて Idle へ戻る
		void EndMeasure(Engine::GameObject::ObjectContext& a_context);

		// 結果を ECSBenchmarkReport.txt へ書き出す(全部を書き直す)
		void WriteReport(const Engine::GameObject::ObjectContext& a_context);

	private:

		//-------------------------------------------------------------------
		// 設定(保存される)
		//-------------------------------------------------------------------
		Core::GUID m_fishModelGUID = Core::DEFAULT_GUID;	// 魚のモデル(四角形)

		int   m_targetFishNum = 1000;		// 出す数
		int   m_fishPerGroup  = 100;		// 同じ色・同じ場所のまわりへ出す数(見分けるためだけ)
		float m_warmupSec     = 1.0f;		// 動き出してから計測を始めるまでの慣らし
		float m_measureSec    = 3.0f;		// 計測の長さ
		float m_breakdownSec  = 2.0f;		// 内訳の計測の長さ(0 なら測らない)

		// 泳ぐ範囲と魚
		float m_areaRadius  = 60.0f;		// 群れの中心をばらまく範囲の半径(m)。高さはこの 0.3 倍
		float m_spawnRadius = 6.0f;			// 魚を群れの中心のまわりへばらまく半径(m)
		float m_fishScale   = 0.25f;		// 魚の大きさ(Cube は 2m 角なので 0.25 で 0.5m)
		float m_fishSpeed   = 10.0f;		// 出したときの速さの目安(m/秒)。泳ぐ速さはボイドの設定で決まる

		//-------------------------------------------------------------------
		// 状態(保存しない)
		//-------------------------------------------------------------------
		EState   m_state = EState::Idle;
		float    m_stateTime = 0.0f;			// 今の状態に入ってからの秒数
		uint32_t m_randomState = 0x12345678u;	// 乱数(毎回同じ並びになるよう固定の種)
		bool     m_isProfilerEnabled = false;	// ワールドのプロファイラを付けたか

		std::vector<Engine::ECS::Entity> m_fishVec = {};	// 出した魚(出した順)
		uint32_t m_groupFishCount = 0;			// 今の群れに出した数(m_fishPerGroup で次の群れへ)
		Math::Vector3 m_groupCenter = {};		// 今の群れの中心
		Math::Color   m_groupColor = {};		// 今の群れの色

		// フレーム時間
		std::chrono::steady_clock::time_point m_lastUpdateTime = {};
		bool   m_hasLastUpdateTime = false;
		double m_smoothFrameMs = 0.0;			// 表示用(なだらかにした値)
		double m_frameMsSum = 0.0;				// 計測中の合計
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
		std::vector<MeasureResult> m_resultVec = {};
		bool m_isReportWritten = true;			// 書き出していない結果があれば false
	};
}
