#include "SystemRunner.h"

#include "Engine/ECS/Schedule/SystemSchedule.h"
#include "Engine/ECS/World/Profiler/ECSWorldProfiler.h"
#include "Engine/JobSystem/JobSystem.h"

namespace Engine::ECS
{
	namespace
	{
		// 処理を回して、所要時間を a_pOutNs へ足し込む : 同期・ジョブ関係なく
		// 分割したタスクは複数のワーカーから同じ置き場へ足すので、代入ではなく加算にする。
		// 読むのは全ジョブを待ち終えたメインスレッドなので、順序は WaitFor 側で揃っている
		template<typename Func>
		void Measure(std::atomic<int64_t>* a_pOutNs, Func&& a_func)
		{
			// 計測しないときは時計も読まない
			if (!a_pOutNs)
			{
				a_func();
				return;
			}

			const auto _begin = std::chrono::steady_clock::now();
			a_func();
			const auto _end = std::chrono::steady_clock::now();

			a_pOutNs->fetch_add(
				std::chrono::duration_cast<std::chrono::nanoseconds>(_end - _begin).count(),
				std::memory_order_relaxed);
		}

		// タスクを丸ごと1回実行する
		void ExecuteTask(SystemTask& a_task, const SystemContext& a_context, std::atomic<int64_t>* a_pOutNs)
		{
			Measure(a_pOutNs, [&]() { a_task.executeFunc(a_task, a_context); });
		}

		// タスクのチャンク [begin, end) を実行する
		void ExecuteTaskRange(SystemTask& a_task, const SystemContext& a_context, uint32_t a_begin, uint32_t a_end, std::atomic<int64_t>* a_pOutNs)
		{
			Measure(a_pOutNs, [&]() { a_task.executeRangeFunc(a_task, a_context, a_begin, a_end); });
		}
	}

	//======================================================================================
	// フェーズのタスクを実行順に回す
	//
	// Job のタスクは待つ相手の後続に積むだけでメインスレッドは止まらない。
	// 同期のタスクは、ぶつかるジョブが終わるのを直前で待ってからその場で回す
	//======================================================================================
	void SystemRunner::Run(const ESystemPhase& a_type, SystemSchedule& a_schedule, const SystemContext& a_context, ECSWorldProfiler* a_pProfiler)
	{
		// フェーズ検索
		auto& _compiledMap = a_schedule.RefCompiledTaskMap();
		auto _cit = _compiledMap.find(a_type);
		if (_cit == _compiledMap.end()) return;

		// フェーズ内システムのチェック
		auto& _compiledVec = _cit->second;
		const uint32_t _taskCount = static_cast<uint32_t>(_compiledVec.size());
		if (_taskCount == 0) return;

		// ジョブシステムがない ・ 止まっているときは全部同期で回す
		Thread::JobSystem* _pJobSystem = a_context.pServices ? a_context.pServices->pJobSystem : nullptr;
		if (_pJobSystem && !_pJobSystem->IsRunning()) _pJobSystem = nullptr;

		// 測るのはプロファイラがあるときと、遅いフレームを記録しているとき
		const bool _isHitchRecording = Core::Debug::IsHitchRecording();
		const bool _isMeasure = (a_pProfiler != nullptr) || _isHitchRecording;

		// このフェーズ用に作り直す : ジョブが要素のアドレスを持つため、以下で resize しない
		m_jobScratch.assign(_taskCount,nullptr);

		// 計測の置き場 : ここより下ではジョブが要素のアドレスを持つので作り直さない
		if (_isMeasure) ResetTaskTimes(_taskCount);

		for (uint32_t _j = 0; _j < _taskCount; ++_j)
		{
			std::atomic<int64_t>* _pOutNs = _isMeasure ? &m_upTaskNsScratch[_j] : nullptr;
			RunTask(_compiledVec, _j, a_context, _pJobSystem, _pOutNs);
		}

		// フェーズの終わりの待ち合わせ
		// フェーズの間には物理の更新やBeginFrameの構造変更が入るので持ち越さない
		if (_pJobSystem)
		{
			for (Thread::Job* _pJob : m_jobScratch)
			{
				if (_pJob) _pJobSystem->WaitFor(_pJob);
			}
		}

		if (_isMeasure) ReportTaskTimes(_compiledVec, a_pProfiler, _isHitchRecording);

		// Job* をフェーズの外へ持ち出さない
		m_jobScratch.clear();
	}

	void SystemRunner::RunTask(
		std::vector<CompileTask>& a_compiledVec,
		uint32_t a_index,
		const SystemContext& a_context,
		Thread::JobSystem* a_pJobSystem,
		std::atomic<int64_t>* a_pOutNs)
	{
		CompileTask& _compiled = a_compiledVec[a_index];
		SystemTask* _pTask = _compiled.pTask;

		// クエリはこのタスクの番で解決する(待つ相手の見分けとチャンク分割の両方に使う)。
		// 構造はフェーズの途中で変わらないので、前のタスクのクエリも同じ世代で揃っている
		const uint32_t _chunkNum = _pTask->prepareFunc ? _pTask->prepareFunc(*_pTask, a_context) : 0;

		CollectDependencies(a_compiledVec, a_index);

		// Jobタスク : 待つ相手の後続に積む メインスレッドは止まらない
		if (_pTask->exec == ETaskExec::Job && a_pJobSystem)
		{
			// 通常のタスク : チャンクを分けて複数のジョブで回す
			if (_pTask->executeRangeFunc)
			{
				// チャンク一覧はメインスレッドで確定させてある(上の prepareFunc)
				if (_chunkNum == 0) return;

				PushRangeJobs(*_pTask, a_index, _chunkNum, a_context, a_pJobSystem, a_pOutNs);
				return;
			}

			// カスタムタスク : 分けられないので1ジョブで積む
			m_jobScratch[a_index] = a_pJobSystem->PushFrameJob(
				[_pTask, _context = a_context, a_pOutNs]() { ExecuteTask(*_pTask, _context, a_pOutNs); },
				m_depScratch);

			// 積めなかった → 下の同期実行へ
			if (m_jobScratch[a_index]) return;
		}

		// 同期タスク : ぶつかるジョブが終わるのを直前で待つ
		WaitDependencies(a_pJobSystem);

		ExecuteTask(*_pTask, a_context, a_pOutNs);
	}

	// 待つ相手を、今フレームのJob*に引き直す
	// nullptr == 同期で走った・積めなかった → もう終わっているので待たない
	void SystemRunner::CollectDependencies(std::vector<CompileTask>& a_compiledVec, uint32_t a_index)
	{
		CompileTask& _compiled = a_compiledVec[a_index];
		const SystemTask* _pTask = _compiled.pTask;

		m_depScratch.clear();
		_compiled.isSkippedVec.assign(_compiled.waitVec.size(), 0);
		for (size_t _w = 0; _w < _compiled.waitVec.size(); ++_w)
		{
			const TaskWait& _wait = _compiled.waitVec[_w];
			Thread::Job* _pJob = m_jobScratch[_wait.index];
			if (!_pJob) continue;

			// 対象のアーキタイプが重ならなければ、同じ型でも触るエンティティは別
			if (_wait.isPerArchetype &&
				!QueryCache::IsOverlap(a_compiledVec[_wait.index].pTask->query, _pTask->query))
			{
				_compiled.isSkippedVec[_w] = 1;
				continue;
			}

			m_depScratch.push_back(_pJob);
		}
	}

	// 待つ相手が終わるまでメインスレッドで待つ : 同期で回すときに使う
	void SystemRunner::WaitDependencies(Thread::JobSystem* a_pJobSystem)
	{
		// 待つ相手があるなら a_pJobSystem は必ず非 null
		for (Thread::Job* _pDep : m_depScratch)
		{
			a_pJobSystem->WaitFor(_pDep);
		}
		m_depScratch.clear();
	}

	//======================================================================================
	// チャンクをワーカーの数のバッチに分けて積む
	//
	// 後ろのタスクはバッチごとではなく、まとめのフェンス 1 つを待つようにする
	//======================================================================================
	void SystemRunner::PushRangeJobs(
		SystemTask& a_task,
		uint32_t a_index,
		uint32_t a_chunkNum,
		const SystemContext& a_context,
		Thread::JobSystem* a_pJobSystem,
		std::atomic<int64_t>* a_pOutNs)
	{
		SystemTask* _pTask = &a_task;
		const uint32_t _batchNum = std::min(a_chunkNum, a_pJobSystem->GetWorkerCount());
		const uint32_t _per = (a_chunkNum + _batchNum - 1) / _batchNum;

		m_batchScratch.clear();
		for (uint32_t _b = 0; _b < a_chunkNum; _b += _per)
		{
			const uint32_t _e = std::min(_b + _per, a_chunkNum);

			Thread::Job* _pBatch = a_pJobSystem->PushFrameJob(
				[_pTask, _context = a_context, _b, _e, a_pOutNs]()
				{
					ExecuteTaskRange(*_pTask, _context, _b, _e, a_pOutNs);
				},
				m_depScratch			// 各バッチが待つ相手の後続になる
			);

			if (_pBatch)
			{
				m_batchScratch.push_back(_pBatch);
				continue;
			}

			// 積めなかった(ジョブシステムが止まった) :
			// フェンスは nullptr を無視して完了扱いにするので、黙って飛ばされないよう
			// 待つ相手を待ってからこの範囲をその場で回す
			WaitDependencies(a_pJobSystem);
			ExecuteTaskRange(*_pTask, a_context, _b, _e, a_pOutNs);
		}

		// 後ろのタスクはバッチごとではなくこのフェンスを待つようにする
		if (m_batchScratch.empty())
		{
			// 全部その場で回した
			m_jobScratch[a_index] = nullptr;
		}
		else if (m_batchScratch.size() == 1)
		{
			m_jobScratch[a_index] = m_batchScratch[0];
		}
		else
		{
			m_jobScratch[a_index] = a_pJobSystem->PushFrameJob([] {}, m_batchScratch);

			// フェンスを積めなかった : 後ろから待てないので、ここで全バッチを待ち切る
			if (!m_jobScratch[a_index])
			{
				for (Thread::Job* _pBatch : m_batchScratch)
				{
					a_pJobSystem->WaitFor(_pBatch);
				}
			}
		}
	}

	void SystemRunner::ResetTaskTimes(uint32_t a_taskCount)
	{
		if (m_taskNsCapacity < a_taskCount)
		{
			m_upTaskNsScratch = std::make_unique<std::atomic<int64_t>[]>(a_taskCount);
			m_taskNsCapacity = a_taskCount;
		}
		for (uint32_t _i = 0; _i < a_taskCount; ++_i)
		{
			m_upTaskNsScratch[_i].store(0, std::memory_order_relaxed);
		}
	}

	// 計測の反映はメインスレッドで全部終わってから行う。
	// 分割したタスクは各バッチの時間の合計(CPU時間)になるので、実際の経過時間より長く出る
	void SystemRunner::ReportTaskTimes(const std::vector<CompileTask>& a_compiledVec, ECSWorldProfiler* a_pProfiler, bool a_isHitchRecording)
	{
		const uint32_t _taskCount = static_cast<uint32_t>(a_compiledVec.size());
		for (uint32_t _i = 0; _i < _taskCount; ++_i)
		{
			const int64_t _ns = m_upTaskNsScratch[_i].load(std::memory_order_relaxed);
			const double _ms = static_cast<double>(_ns) / 1'000'000.0;
			if (a_pProfiler) a_pProfiler->RecordTaskTime(a_compiledVec[_i].pTask, _ms);

			// 遅いフレームの記録 : 短いものは送らない(毎フレーム全タスクぶん文字列を作らない)
			constexpr double HITCH_MIN_MS = 0.3;
			if (a_isHitchRecording && _ms >= HITCH_MIN_MS)
			{
				Core::Debug::ReportHitch("System", a_compiledVec[_i].pTask->name, _ms);
			}
		}
	}
}
