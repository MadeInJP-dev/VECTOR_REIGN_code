#include "ECSWorldProfiler.h"

#include "Engine/ECS/World/World.h"
#include "Engine/ECS/World/EntityManager/ArchetypeStorage/Archetype.h"
#include "Engine/ECS/World/EntityManager/ArchetypeStorage/Chunk.h"

#include <ctime>
#include <format>

namespace Engine::ECS
{
	namespace
	{
		// 書き出す先(作業ディレクトリからの相対)。起動のたびに作り直す
		constexpr const char* PROFILE_LOG_FILE_PATH = "ECSProfileLog.txt";

		// 書き出すタスクの数の上限
		constexpr size_t MAX_REPORT_TASK_NUM = 30;
	}

	void AppendECSProfileLog(const std::string& a_text)
	{
		static bool s_isFileCreated = false;

		std::ofstream _file(PROFILE_LOG_FILE_PATH, s_isFileCreated ? (std::ios::out | std::ios::app) : (std::ios::out | std::ios::trunc));
		if (!_file.is_open()) return;

		if (!s_isFileCreated)
		{
			const std::time_t _now = std::time(nullptr);
			std::tm _local = {};
			localtime_s(&_local, &_now);
			char _dateBuf[64] = {};
			std::strftime(_dateBuf, sizeof(_dateBuf), "%Y-%m-%d %H:%M:%S", &_local);

#ifdef _DEBUG
			const char* _configName = "Debug";
#else
			const char* _configName = "Release";
#endif
			_file << "# ECS の計測 " << _dateBuf << " / " << _configName << "(起動設定の isECSProfileLog で切り替え)\n";
			s_isFileCreated = true;
		}

		_file << a_text << '\n';
	}

	ECSWorldProfiler::ECSWorldProfiler(const World* a_pOwner)
		: m_pOwner(a_pOwner)
	{}

	ECSWorldProfiler::~ECSWorldProfiler()
	{}

	//======================================================================================
	// 取り直し
	//======================================================================================
	void ECSWorldProfiler::Capture()
	{
		if (!m_pOwner) return;

		m_snapshot.captureCount++;
		m_snapshot.archetypeGeneration = m_pOwner->m_entityManager.GetArchetypeGeneration();

		CaptureEntity();
		CaptureArchetypes();			// メモリの使用量もここで数える
		CaptureComponentUsage();		// アーキタイプの結果を使う
		CaptureSystemTasks();
		CaptureSchedules();
		CaptureResources();
		CaptureStructuralChange();
		CapturePhaseTimes();
	}

	void ECSWorldProfiler::ResetTaskTimings()
	{
		m_taskTimingMap.clear();
		m_structuralTotal = {};
		m_phaseTimingArray.fill({});
	}

	//======================================================================================
	// 計測の結果を書き出す
	//--------------------------------------------------------------------------------------
	// フレーム数は Update フェーズの回数で数える(読み込み中は Update フェーズが回らない)。
	// フェーズの時間はメインスレッドから見た実時間、タスクの時間は Job なら全バッチの CPU 時間の合計
	//======================================================================================
	void ECSWorldProfiler::WriteReport(const std::string& a_sceneName)
	{
		Capture();

		uint64_t _frameNum = 0;
		for (const ECSPhaseTimeProfile& _phase : m_snapshot.phaseTimes)
		{
			if (_phase.phase == ESystemPhase::Update) _frameNum = _phase.callCount;
		}
		if (_frameNum == 0) return;

		const double _frames = static_cast<double>(_frameNum);

		std::string _out = std::format("\n== シーン {} : {} フレーム ==\n", a_sceneName, _frameNum);
		_out += std::format("エンティティ {} / アーキタイプ {} / チャンク 使用 {}(確保 {})\n",
			m_snapshot.entity.aliveCount, m_snapshot.archetypes.size(),
			m_snapshot.memory.usedChunkCount, m_snapshot.memory.totalChunkCount);

		// 並び
		size_t _cyclicNum = 0;
		size_t _ambiguityNum = 0;
		for (const ECSPhaseScheduleProfile& _schedule : m_snapshot.schedules)
		{
			_cyclicNum += _schedule.cyclicTaskNames.size();
			_ambiguityNum += _schedule.ambiguities.size();
		}
		_out += std::format("並び : 循環 {} / 前後未確定 {}\n", _cyclicNum, _ambiguityNum);
		for (const ECSPhaseScheduleProfile& _schedule : m_snapshot.schedules)
		{
			for (const std::string& _name : _schedule.cyclicTaskNames)
			{
				_out += std::format("  循環 : {} / {}\n", magic_enum::enum_name(_schedule.phase), _name);
			}
		}

		// フェーズ
		double _phaseTotalMs = 0.0;
		_out += "\nフェーズの実時間(1フレームあたり ms。Job の待ちを含む)\n";
		for (const ECSPhaseTimeProfile& _phase : m_snapshot.phaseTimes)
		{
			_phaseTotalMs += _phase.totalMs;
			_out += std::format("  {:>8.3f}  {}\n", _phase.totalMs / _frames, magic_enum::enum_name(_phase.phase));
		}
		_out += std::format("  {:>8.3f}  合計\n", _phaseTotalMs / _frames);

		// 構造変更
		const ECSStructuralTotalProfile& _total = m_snapshot.structural.total;
		_out += "\n構造変更(1フレームあたり ms / 全体の数)\n";
		_out += std::format("  {:>8.3f}  生成 {} 体\n", _total.createMs / _frames, _total.createdNum);
		_out += std::format("  {:>8.3f}  引っ越し {} 体\n", _total.changeMs / _frames, _total.changedNum);
		_out += std::format("  {:>8.3f}  削除 {} 体\n", _total.removeMs / _frames, _total.removedNum);

		// タスク : 合計時間の長い順
		std::vector<const ECSSystemTaskProfile*> _taskVec = {};
		for (const ECSSystemTaskProfile& _task : m_snapshot.systemTasks)
		{
			if (_task.callCount > 0) _taskVec.push_back(&_task);
		}
		std::sort(_taskVec.begin(), _taskVec.end(),
			[](const ECSSystemTaskProfile* a_pL, const ECSSystemTaskProfile* a_pR) { return a_pL->totalMs > a_pR->totalMs; });
		if (_taskVec.size() > MAX_REPORT_TASK_NUM) _taskVec.resize(MAX_REPORT_TASK_NUM);

		_out += "\nタスク(1フレームあたり ms / 最大 ms。Job は CPU 時間の合計)\n";
		for (const ECSSystemTaskProfile* _pTask : _taskVec)
		{
			_out += std::format("  {:>8.3f} {:>8.3f}  {:<4}  {:<15}  {}\n",
				_pTask->totalMs / _frames, _pTask->maxMs, _pTask->isJob ? "Job" : "Main",
				magic_enum::enum_name(_pTask->phase), _pTask->name);
		}

		AppendECSProfileLog(_out);
	}

	//======================================================================================
	// 計測フック
	//======================================================================================
	void ECSWorldProfiler::RecordTaskTime(const SystemTask* a_pTask, double a_ms)
	{
		TaskTiming& _timing = m_taskTimingMap[a_pTask];

		_timing.lastMs = a_ms;
		_timing.averageMs = (_timing.callCount == 0)
			? a_ms
			: _timing.averageMs + (a_ms - _timing.averageMs) * TASK_AVERAGE_RATE;
		_timing.maxMs = std::max(_timing.maxMs, a_ms);
		_timing.totalMs += a_ms;
		_timing.callCount++;
	}

	void ECSWorldProfiler::RecordPhaseTime(ESystemPhase a_phase, double a_ms)
	{
		const size_t _index = static_cast<size_t>(a_phase);
		if (_index >= m_phaseTimingArray.size()) return;

		m_phaseTimingArray[_index].totalMs += a_ms;
		m_phaseTimingArray[_index].callCount++;
	}

	void ECSWorldProfiler::RecordCreated(size_t a_num, double a_ms)
	{
		m_createdSinceCapture += a_num;
		m_structuralTotal.createdNum += a_num;
		m_structuralTotal.createMs += a_ms;
	}

	void ECSWorldProfiler::RecordChanged(size_t a_num, double a_ms)
	{
		m_changedSinceCapture += a_num;
		m_structuralTotal.changedNum += a_num;
		m_structuralTotal.changeMs += a_ms;
	}

	void ECSWorldProfiler::RecordRemoved(size_t a_num, double a_ms)
	{
		m_removedSinceCapture += a_num;
		m_structuralTotal.removedNum += a_num;
		m_structuralTotal.removeMs += a_ms;
	}

	//======================================================================================
	// Capture の中身
	//======================================================================================
	void ECSWorldProfiler::CaptureEntity()
	{
		const EntityTable& _entityManager = m_pOwner->m_entityManager.GetEntityTable();

		ECSEntityProfile& _out = m_snapshot.entity;
		_out.aliveCount = _entityManager.GetAliveCount();
		_out.slotCount = _entityManager.GetSlotCount();
		_out.recycleCount = _entityManager.GetRecycleCount();
	}

	void ECSWorldProfiler::CaptureArchetypes()
	{
		const ArchetypeStorage& _archetypeManager = m_pOwner->m_entityManager.GetArchetypeStorage();
		const std::vector<ComponentMeta>& _metaVec = m_pOwner->GetAllComponentMetaData();

		//------------------------------------------------------------------
		// チャンクのメモリ
		//------------------------------------------------------------------
		const ChunkAllocator& _allocator = _archetypeManager.GetChunkAllocator();

		ECSChunkMemoryProfile& _memory = m_snapshot.memory;
		_memory = {};
		_memory.blockCount = _allocator.GetBlockCount();
		_memory.blockChunkNum = _allocator.GetBlockChunkNum();
		_memory.totalChunkCount = _allocator.GetTotalChunkCount();
		_memory.freeChunkCount = _allocator.GetFreeChunkCount();
		_memory.usedChunkCount = _memory.totalChunkCount - _memory.freeChunkCount;
		_memory.chunkBytes = ChunkAllocator::CHUNK_MEMORY_SIZE;
		_memory.reservedBytes = _memory.totalChunkCount * ChunkAllocator::CHUNK_MEMORY_SIZE;

		//------------------------------------------------------------------
		// アーキタイプ
		//------------------------------------------------------------------
		const auto& _archetypeVec = _archetypeManager.GetArchetypeVec();

		auto& _outVec = m_snapshot.archetypes;
		_outVec.clear();
		_outVec.reserve(_archetypeVec.size());

		for (size_t _i = 0; _i < _archetypeVec.size(); ++_i)
		{
			const Archetype& _archetype = *_archetypeVec[_i];

			ECSArchetypeProfile& _out = _outVec.emplace_back();
			_out.index = _i;
			_out.signature = _archetype.signature;
			_out.chunkCapacity = _archetype.chunkCapacity;
			_out.maxAlign = _archetype.maxAlign;

			// コンポーネント配列の配置
			_out.entityStride = sizeof(Entity);
			_out.layoutBytes = sizeof(Entity) * _archetype.chunkCapacity;	// 先頭のエンティティ配列
			for (const auto& [_typeID, _layout] : _archetype.layoutVec)
			{
				ECSComponentLayoutProfile& _comp = _out.components.emplace_back();
				_comp.typeID = _typeID;
				_comp.offset = _layout.offset;
				_comp.stride = _layout.stride;
				if (_typeID < _metaVec.size())
				{
					const ComponentMeta& _meta = _metaVec[_typeID];
					_comp.name = _meta.name;
					_comp.size = _meta.compSize;
					_comp.align = _meta.compAlign;
				}

				_out.entityStride += _layout.stride;
				_out.layoutBytes = std::max(_out.layoutBytes, _layout.offset + _layout.stride * _archetype.chunkCapacity);
			}


			// チャンク
			_out.chunks.reserve(_archetype.chunks.size());
			for (const Chunk* _pChunk : _archetype.chunks)
			{
				ECSChunkProfile& _chunk = _out.chunks.emplace_back();
				_chunk.address = reinterpret_cast<uintptr_t>(_pChunk->data);
				_chunk.count = _pChunk->count;
				_chunk.isFreeChunk = (_pChunk == _archetype.pFreeChunk);

				_out.entityCount += _pChunk->count;
			}

			_memory.liveBytes += static_cast<size_t>(_out.entityCount) * _out.entityStride;
		}
	}

	void ECSWorldProfiler::CaptureComponentUsage()
	{
		const std::vector<ComponentMeta>& _metaVec = m_pOwner->GetAllComponentMetaData();

		auto& _outVec = m_snapshot.components;
		_outVec.clear();
		_outVec.resize(_metaVec.size());

		for (size_t _i = 0; _i < _metaVec.size(); ++_i)
		{
			ECSComponentUsageProfile& _out = _outVec[_i];
			_out.typeID = static_cast<ComponentTypeID>(_i);
			_out.name = _metaVec[_i].name;
			_out.size = _metaVec[_i].compSize;
			_out.align = _metaVec[_i].compAlign;
		}

		// 直前に取ったアーキタイプの結果から数える
		for (const ECSArchetypeProfile& _archetype : m_snapshot.archetypes)
		{
			for (const ECSComponentLayoutProfile& _comp : _archetype.components)
			{
				if (_comp.typeID >= _outVec.size()) continue;

				_outVec[_comp.typeID].archetypeCount++;
				_outVec[_comp.typeID].entityCount += _archetype.entityCount;
			}
		}
	}

	void ECSWorldProfiler::CaptureSystemTasks()
	{
		const SystemSchedule& _systemManager = m_pOwner->m_systemSchedule;
		const auto& _taskMap = _systemManager.GetCompileTaskMap();
		const auto& _compiledMap = _systemManager.GetCompiledTaskMap();
		const auto& _reportMap = _systemManager.GetScheduleReportMap();
		const uint64_t _generation = m_snapshot.archetypeGeneration;

		auto& _outVec = m_snapshot.systemTasks;
		_outVec.clear();

		// フェーズの定義順に並べる
		for (int _phase = 0; _phase < static_cast<int>(ESystemPhase::Num); ++_phase)
		{
			const ESystemPhase _type = static_cast<ESystemPhase>(_phase);

			auto _it = _taskMap.find(_type);
			if (_it == _taskMap.end()) continue;

			// 待ち合わせと診断(並びはソート結果と同じ)
			auto _compiledIt = _compiledMap.find(_type);
			const std::vector<CompileTask>* _pCompiledVec =
				(_compiledIt != _compiledMap.end()) ? &_compiledIt->second : nullptr;

			auto _reportIt = _reportMap.find(_type);
			const PhaseScheduleReport* _pReport =
				(_reportIt != _reportMap.end()) ? &_reportIt->second : nullptr;

			uint32_t _order = 0;
			for (size_t _index = 0; _index < _it->second.size(); ++_index)
			{
				const SystemTask* _pTask = _it->second[_index];
				if (!_pTask) continue;

				ECSSystemTaskProfile& _out = _outVec.emplace_back();
				_out.phase = _type;
				_out.order = _order++;
				_out.name = _pTask->name;
				_out.readNames = ToComponentNames(_pTask->readSig);
				_out.writeNames = ToComponentNames(_pTask->writeSig);
				_out.readResourceNames = ToResourceNames(_pTask->resReadSig);
				_out.writeResourceNames = ToResourceNames(_pTask->resWriteSig);
				_out.afterNames = _pTask->afterNames;
				_out.beforeNames = _pTask->beforeNames;

				// 実行のされ方
				_out.isJob = (_pTask->exec == ETaskExec::Job);
				if (_pCompiledVec && _index < _pCompiledVec->size())
				{
					const CompileTask& _compiled = (*_pCompiledVec)[_index];
					for (size_t _w = 0; _w < _compiled.waitVec.size(); ++_w)
					{
						const TaskWait& _wait = _compiled.waitVec[_w];
						if (_wait.index >= _pCompiledVec->size()) continue;
						const SystemTask* _pWait = (*_pCompiledVec)[_wait.index].pTask;
						if (!_pWait) continue;

						_out.waitNames.push_back(_pWait->name);
						if (_wait.isPerArchetype) _out.perArchetypeWaitNames.push_back(_pWait->name);
						if (_w < _compiled.isSkippedVec.size() && _compiled.isSkippedVec[_w])
						{
							_out.skippedWaitNames.push_back(_pWait->name);
						}
					}
				}
				if (_pReport)
				{
					const auto& _cyclicVec = _pReport->cyclicTaskVec;
					_out.isCyclic = std::find(_cyclicVec.begin(), _cyclicVec.end(), _pTask) != _cyclicVec.end();

					for (const ScheduleAmbiguity& _amb : _pReport->ambiguityVec)
					{
						if (_amb.pEarlier == _pTask || _amb.pLater == _pTask) _out.ambiguityCount++;
					}
				}

				// クエリ : 一度も回っていないもの(カスタムタスクを含む)は持っていない
				const QueryCache& _query = _pTask->query;
				_out.hasQuery = (_query.generation != QueryCache::INVALID_GENERATION);
				if (_out.hasQuery)
				{
					_out.isQueryStale = _query.IsStale(_generation);
					_out.matchedChunkCount = _query.chunkVec.size();

					// 古いキャッシュのチャンクは別のアーキタイプへ貸し直されているかもしれないので数えない
					if (!_out.isQueryStale)
					{
						for (const Chunk* _pChunk : _query.chunkVec)
						{
							if (_pChunk) _out.matchedEntityCount += _pChunk->count;
						}
					}
				}

				// 実行時間
				auto _timingIt = m_taskTimingMap.find(_pTask);
				if (_timingIt != m_taskTimingMap.end())
				{
					const TaskTiming& _timing = _timingIt->second;
					_out.lastMs = _timing.lastMs;
					_out.averageMs = _timing.averageMs;
					_out.maxMs = _timing.maxMs;
					_out.totalMs = _timing.totalMs;
					_out.callCount = _timing.callCount;
				}
			}
		}
	}

	void ECSWorldProfiler::CaptureSchedules()
	{
		const auto& _reportMap = m_pOwner->m_systemSchedule.GetScheduleReportMap();

		auto& _outVec = m_snapshot.schedules;
		_outVec.clear();

		// フェーズの定義順に並べる
		for (int _phase = 0; _phase < static_cast<int>(ESystemPhase::Num); ++_phase)
		{
			const ESystemPhase _type = static_cast<ESystemPhase>(_phase);

			auto _it = _reportMap.find(_type);
			if (_it == _reportMap.end()) continue;

			const PhaseScheduleReport& _report = _it->second;

			ECSPhaseScheduleProfile& _out = _outVec.emplace_back();
			_out.phase = _type;
			_out.isSorted = _report.isSorted;

			for (const SystemTask* _pTask : _report.cyclicTaskVec)
			{
				if (_pTask) _out.cyclicTaskNames.push_back(_pTask->name);
			}

			for (const ScheduleAmbiguity& _amb : _report.ambiguityVec)
			{
				if (!_amb.pEarlier || !_amb.pLater) continue;

				ECSScheduleAmbiguityProfile& _outAmb = _out.ambiguities.emplace_back();
				_outAmb.earlierName = _amb.pEarlier->name;
				_outAmb.laterName = _amb.pLater->name;
				_outAmb.conflictNames = ToComponentNames(_amb.conflictSig);
				for (const std::string& _resName : ToResourceNames(_amb.resConflictSig))
				{
					_outAmb.conflictNames.push_back("[Res] " + _resName);
				}
			}

			for (const auto& [_pReader, _pWriter] : _report.overriddenRawVec)
			{
				if (!_pReader || !_pWriter) continue;
				_out.overriddenRaws.push_back(_pReader->name + " <- " + _pWriter->name);
			}
			_out.unknownOrders = _report.unknownOrderVec;
		}
	}

	void ECSWorldProfiler::CaptureResources()
	{
		auto& _outVec = m_snapshot.resources;
		_outVec.clear();

		// 添え字が ID なので、ID の順に並ぶ
		const auto& _resourceArray = m_pOwner->m_resourceStore.GetResourceArray();
		for (size_t _id = 0; _id < _resourceArray.size(); ++_id)
		{
			const auto& _upWrapper = _resourceArray[_id];
			if (!_upWrapper) continue;

			ECSResourceProfile& _out = _outVec.emplace_back();
			_out.id = static_cast<ResourceTypeID>(_id);
			_out.name = std::string(_upWrapper->GetTypeName());
			_out.size = _upWrapper->GetTypeSize();
		}
	}

	void ECSWorldProfiler::CaptureStructuralChange()
	{
		const CommandBuffer& _commandBuffer = m_pOwner->m_commandBuffer;

		ECSStructuralChangeProfile& _out = m_snapshot.structural;
		_out.created = m_createdSinceCapture;
		_out.changed = m_changedSinceCapture;
		_out.removed = m_removedSinceCapture;
		_out.total = m_structuralTotal;

		_out.pendingCreate = _commandBuffer.GetCreateCount();
		_out.pendingChange = _commandBuffer.GetChangeCount();
		_out.pendingRemove = _commandBuffer.GetRemoveCount();
		_out.pendingRefresh = _commandBuffer.GetRefreshCount();

		// 次の Capture までの分を数え直す
		m_createdSinceCapture = 0;
		m_changedSinceCapture = 0;
		m_removedSinceCapture = 0;
	}

	void ECSWorldProfiler::CapturePhaseTimes()
	{
		auto& _outVec = m_snapshot.phaseTimes;
		_outVec.clear();

		for (size_t _index = 0; _index < m_phaseTimingArray.size(); ++_index)
		{
			const PhaseTiming& _timing = m_phaseTimingArray[_index];
			if (_timing.callCount == 0) continue;

			ECSPhaseTimeProfile& _out = _outVec.emplace_back();
			_out.phase = static_cast<ESystemPhase>(_index);
			_out.totalMs = _timing.totalMs;
			_out.callCount = _timing.callCount;
		}
	}

	std::vector<std::string> ECSWorldProfiler::ToComponentNames(const Signature& a_sig) const
	{
		const std::vector<ComponentMeta>& _metaVec = m_pOwner->GetAllComponentMetaData();

		std::vector<std::string> _names = {};
		for (size_t _i = 0; _i < a_sig.size() && _i < _metaVec.size(); ++_i)
		{
			if (a_sig.test(_i)) _names.push_back(_metaVec[_i].name);
		}
		return _names;
	}

	std::vector<std::string> ECSWorldProfiler::ToResourceNames(const ResourceSignature& a_sig) const
	{
		std::vector<std::string> _names = {};
		if (a_sig.none()) return _names;

		// シグネチャのビット数と配列の長さはどちらも MAX_RESOURCE_TYPES
		const auto& _resourceArray = m_pOwner->m_resourceStore.GetResourceArray();
		for (size_t _i = 0; _i < a_sig.size(); ++_i)
		{
			if (!a_sig.test(_i)) continue;

			if (_resourceArray[_i])
			{
				_names.push_back(std::string(_resourceArray[_i]->GetTypeName()));
			}
			else
			{
				_names.push_back("Resource#" + std::to_string(_i));
			}
		}
		return _names;
	}
}
