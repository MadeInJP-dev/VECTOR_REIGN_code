#pragma once

#include "Engine/ECS/Schedule/SystemPhase.h"

namespace Engine::ECS
{
	class SystemSchedule;
	class ECSWorldProfiler;
	struct SystemContext;

	//==========================================================================================
	// タスクを実際に回す
	//
	// 並び順と待ち合わせの相手は SystemSchedule が決めたものを使う。
	// ここが持つのは、1回の実行の間だけ有効な作業領域
	//==========================================================================================
	class SystemRunner
	{
	public:

		/// <summary>
		/// フェーズのタスクを実行順に回す
		/// </summary>
		/// <param name="a_pProfiler">渡したときだけタスクごとの時間を計って渡す(実行には影響しない)</param>
		void Run(const ESystemPhase& a_type, SystemSchedule& a_schedule, const SystemContext& a_context, ECSWorldProfiler* a_pProfiler = nullptr);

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
