#pragma once

namespace Engine::Time
{
	//==========================================================================================
	// メインスレッドが止まったときの記録(フリーズの原因探し)。持ち主は MainEngine
	//
	// 別スレッドで見張り、メインスレッドのフレームが一定時間(FIRST_REPORT_SEC)進まなければ
	// HangLog.txt(作業ディレクトリ)へ次のものを書く。
	//   ・止まる直前にメインスレッドが通った段(MarkPhase で残した印。新しい順)
	//   ・GPU の様子(フェンスの打った値 / 終わった値・デバイスが落ちているか)と読み込み中の数
	//   ・全スレッドの呼び出し履歴(PDB があれば関数名と行)
	// あわせて HangDump.dmp(ミニダンプ)も書く。Visual Studio で開けばスレッドごとの位置が見られる。
	//
	// 止まったままなら SECOND_REPORT_SEC でもう一度書く(同じ場所なら固まっている、違えば回っている)。
	// 動き出したら止まっていた時間を書く(長い読み込みだっただけか、本当に固まったかの見分け)。
	//
	// ・リリースでも動く(ログのマクロを通さず、ファイルへ直接書く)
	// ・デバッガで止めている間は数えない(見張り役も止まるので、その飛びを見て数え直す)
	//==========================================================================================
	class HangWatchdog
	{
	public:

		HangWatchdog() = default;
		~HangWatchdog();

		NON_COPYABLE_NON_MOVABLE(HangWatchdog);

		/// <summary>
		/// 見張りを始める。メインスレッドから呼ぶ(呼んだスレッドを見張る相手として覚える)
		/// </summary>
		/// <param name="a_describeState">止まったときに書く様子(GPU・読み込みなど)を返す。見張り役のスレッドから呼ばれる</param>
		void Init(std::function<std::string()> a_describeState);

		/// <summary>
		/// 見張りをやめてスレッドを止める
		/// </summary>
		void Release();

		/// <summary>
		/// 見張るかどうか。メインループを抜けた後(終了処理)は切る
		/// </summary>
		/// <param name="a_isEnabled">見張るなら true</param>
		void SetEnabled(bool a_isEnabled);

		/// <summary>
		/// メインスレッドのフレームが進んだことを知らせる(毎フレーム1回)
		/// </summary>
		void Heartbeat();

		/// <summary>
		/// 今どの段を通っているかの印を残す(止まったときに直前の印を書く)
		/// </summary>
		/// <param name="a_label">段の名前。文字列リテラルなど、プログラムの終わりまで残る文字列を渡すこと</param>
		/// <remarks>軽い(書き込み数回だけ)ので、フレームの中で何度呼んでもよい。どのスレッドからも呼べる</remarks>
		static void MarkPhase(const char* a_label);

	private:

		/// <summary>
		/// 見張り役のスレッドの中身
		/// </summary>
		void ThreadMain();

		/// <summary>
		/// 止まっている様子を書く
		/// </summary>
		/// <param name="a_stallSec">止まっている時間(秒)</param>
		/// <param name="a_isWriteDump">ミニダンプも書くか</param>
		void WriteReport(double a_stallSec, bool a_isWriteDump);

		/// <summary>
		/// ログへ書く(ファイルと VS の出力の両方)
		/// </summary>
		/// <param name="a_text">書く文字(UTF-8)</param>
		void WriteText(const std::string& a_text);

	private:

		// 止まったとみなして1回目を書くまでの時間 / 2回目を書くまでの時間
		static constexpr double FIRST_REPORT_SEC = 5.0;
		static constexpr double SECOND_REPORT_SEC = 15.0;

		// 見張る間隔
		static constexpr uint32_t CHECK_INTERVAL_MS = 250;

		// 見張り役自身がこれより長く起きられなかったら、プロセスごと止められていた(デバッガ・スリープ)とみなす
		static constexpr double SELF_SUSPEND_SEC = 2.0;

		std::thread				m_thread = {};
		std::mutex				m_mutex;					// m_isRunning と起こす合図を守る
		std::condition_variable	m_condition;
		bool					m_isRunning = false;

		std::atomic<bool>		m_isEnabled = false;
		std::atomic<int64_t>	m_lastHeartbeatNs = 0;		// 最後にフレームが進んだ時刻(steady_clock、0 ならまだ)
		std::atomic<uint64_t>	m_frameCount = 0;

		uint32_t				m_mainThreadID = 0;			// 見張る相手(Win32 のスレッドID)
		std::function<std::string()> m_describeState = nullptr;

		std::ofstream			m_file = {};
		bool					m_isSymbolReady = false;	// 名前引き(dbghelp)の用意が済んだか
	};
}
