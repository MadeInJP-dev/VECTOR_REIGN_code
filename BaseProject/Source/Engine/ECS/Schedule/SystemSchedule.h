#pragma once

#include "SystemPhase.h"
#include "SystemContext.h"
#include "Engine/ECS/ComponentRegistry/ComponentMetaRegistry.h"
#include "SystemTask.h"
#include "ScheduleReport.h"

namespace Engine::ECS
{
	//==========================================================================================
	// システムの管理
	//
	// タスクはフェーズごとにソートされた順に回す。
	//   MainThread : メインスレッドでその場で実行する
	//   Job        : ワーカーへ積む。RegisterTask のものはチャンクを分けて複数のジョブで回し、
	//                カスタムタスクは1ジョブで回す
	//
	// 読み書きシグネチャが衝突するタスク同士は、後ろのタスクの直前(同期)か
	// 後続として積む(Job)ことで待ち合わせる。フェーズの終わりでは全ジョブを待つ。
	//
	// 衝突がどちらもクエリの配列越し(RegisterTask の型)だけで起きている組は、
	// 実行時にクエリが一致したアーキタイプを突き合わせ、重ならなければ待たない。
	// 型は同じでも対象のエンティティが別(例 : 加減速の有無で分かれた積分)なら並んで走れる。
	// フェーズの途中では構造が変わらない(予約は BeginFrame で反映する)ことが前提。
	// リソース・カスタムタスク・TaskAccess::Reads / Writes が絡む衝突は、型だけで判断する。
	//
	// シグネチャに出てこない依存(コリジョンワールドへの submit、デバッグ描画、
	// オーディオ、構造変更の予約等)は拾えないので、Job にするタスクは
	// 宣言したもの以外に触らないこと(オプトイン)。
	// またチャンクを分けて同時に回すので、別のエンティティへ書き込むタスクは Job にしないこと
	//==========================================================================================
	class SystemSchedule
	{
	public:

		/// <summary>登録されたタスクをフェーズごとにソートする</summary>
		void Sort();

		/// <summary>タスクの登録 : 登録したタスクの実体を返す(依存の追加宣言に使う。アドレスは動かない)</summary>
		SystemTask* AddSystemTask(
			ESystemPhase a_systemType,const SystemTask& a_systemTask,const std::string& a_taskName
		);

		// ---- アクセサ ----
		const std::unordered_map<ESystemPhase, std::vector<SystemTask*>>& GetCompileTaskMap() const;

		// 実行時の待ち合わせまで組んだもの(待つ相手の並び位置を持つ)
		const std::unordered_map<ESystemPhase, std::vector<CompileTask>>& GetCompiledTaskMap() const { return m_compiledTaskMap; }
		std::unordered_map<ESystemPhase, std::vector<CompileTask>>& RefCompiledTaskMap() { return m_compiledTaskMap; }

		/// <summary>並びの診断</summary>
		const std::unordered_map<ESystemPhase, PhaseScheduleReport>& GetScheduleReportMap() const { return m_scheduleReportMap; }

	private:

		// 並べ方の元になるグラフを組む : 明示の順序 + RAW(明示で逆向きが決まっている組は除く)。
		// 打ち消した RAW と、見つからなかった順序の宣言は a_report へ残す
		void BuildPhaseGraph(
			const std::vector<SystemTask*>& a_taskVec,
			ScheduleAdjacency& a_outAdj,
			PhaseScheduleReport& a_report
		);

		// ソート失敗(依存の循環)時に、巻き込まれたタスクをログへ出して
		// 登録順で末尾へ足す。黙って実行されなくなるのを防ぐための後始末。
		void ReportSortFailure(
			ESystemPhase a_phase,
			const std::vector<SystemTask*>& a_allTaskVec,
			std::vector<SystemTask*>& a_sortedTaskVec,
			const ScheduleAdjacency& a_adj
		);

		// 並びの診断を作る : 循環に巻き込まれたものと、前後が決まっていない衝突を集める
		void BuildScheduleReport(
			ESystemPhase a_phase,
			const std::vector<SystemTask*>& a_allTaskVec,
			const std::vector<SystemTask*>& a_sortedTaskVec,
			size_t a_sortedCount,
			const ScheduleAdjacency& a_adj,
			PhaseScheduleReport& a_report
		);

	private:

		// 登録されているタスク
		//
		// ソート結果は SystemTask* で持つので、実体のアドレスが動くと壊れる。
		// 遅延初期化のシステムが実行中にタスクを積む経路があり、
		// vector<SystemTask> のままだと push_back の再確保で
		// ソート済みのポインタがぶら下がるため、実体を個別に確保する
		std::unordered_map<ESystemPhase, std::vector<std::unique_ptr<SystemTask>>> m_systemTaskMap = {};

		// ソート後のタスク
		std::unordered_map<ESystemPhase, std::vector<SystemTask*>> m_compileTaskMap = {};

		// コンパイル済みタスク
		std::unordered_map<ESystemPhase, std::vector<CompileTask>> m_compiledTaskMap = {};

		// 並びの診断(Sort のたびに作り直す)
		std::unordered_map<ESystemPhase, PhaseScheduleReport> m_scheduleReportMap = {};

		// 変更があるかどうか
		bool m_isChange = false;
	};

}
