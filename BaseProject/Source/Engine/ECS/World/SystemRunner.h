#pragma once

#include "Engine/ECS/Schedule/SystemPhase.h"

namespace Engine::ECS
{
	class SystemSchedule;
	class ECSWorldProfiler;
	struct SystemContext;
	struct SystemTask;
	struct CompileTask;

	/// <summary>
	/// タスクを実際に回す
	///
	/// 並び順と待ち合わせの相手は SystemSchedule が決めたものを使う。
	/// ここが持つのは、1回の実行の間だけ有効な作業領域
	/// </summary>
	class SystemRunner
	{
	public:

		/// <summary>
		/// フェーズのタスクを実行順に回す
		/// </summary>
		/// <param name="a_pProfiler">渡したときだけタスクごとの時間を計って渡す(実行には影響しない)</param>
		void Run(const ESystemPhase& a_type, SystemSchedule& a_schedule, const SystemContext& a_context, ECSWorldProfiler* a_pProfiler = nullptr);

	private:

		// 1タスクを回す : Job なら積み、同期ならその場で回す
		void RunTask(
			std::vector<CompileTask>& a_compiledVec,
			uint32_t a_index,
			const SystemContext& a_context,
			Thread::JobSystem* a_pJobSystem,
			std::atomic<int64_t>* a_pOutNs);

		// 待つ相手を m_depScratch へ集める
		void CollectDependencies(std::vector<CompileTask>& a_compiledVec, uint32_t a_index);
		void WaitDependencies(Thread::JobSystem* a_pJobSystem);

		// チャンクを分けて複数のジョブで積む
		void PushRangeJobs(
			SystemTask& a_task,
			uint32_t a_index,
			uint32_t a_chunkNum,
			const SystemContext& a_context,
			Thread::JobSystem* a_pJobSystem,
			std::atomic<int64_t>* a_pOutNs);

		void ResetTaskTimes(uint32_t a_taskCount);
		void ReportTaskTimes(const std::vector<CompileTask>& a_compiledVec, ECSWorldProfiler* a_pProfiler, bool a_isHitchRecording);

	private:

		// ランタイム中メンバ : Run 1回の間だけ有効
		std::vector<Thread::Job*> m_jobScratch;				// 並び位置 → いまフレームのジョブ
		std::vector<Thread::Job*> m_depScratch;				// 1タスク分の待つ相手

		std::vector<Thread::Job*> m_batchScratch;			// 1タスクを分割した際のジョブたち

		// 並び位置 → 計測時間(ns)
		// 分割したタスクは複数のワーカーが同時に足し込むのでアトミックで持つ。
		// アトミックはムーブできず vector の assign / resize が使えないため配列で持ち、
		// 足りないときだけ Run の先頭(ジョブが1つも走っていない時点)で作り直す
		std::unique_ptr<std::atomic<int64_t>[]> m_upTaskNsScratch = nullptr;
		uint32_t m_taskNsCapacity = 0;
	};
}
