#include "ECSBenchmark.h"

#include "Engine/ECS/Schedule/SystemContext.h"	// ObjectContext が運ぶサービス群
#include "Engine/ECS/World/World.h"
#include "Engine/ECS/World/Profiler/ECSWorldProfiler.h"
#include "Engine/ECS/Components/TransientTag.h"
#include "Engine/JobSystem/JobSystem.h"
#include "Engine/EditorField/EditorField.h"
#include "Engine/Graphics/GraphicsEngine.h"
#include "Engine/Graphics/Frame/DrawSubmitter/DrawSubmitter.h"

#include "Application/Components/Transform/LocalTransformComponent.h"
#include "Application/Components/Transform/WorldMatrixComponent.h"
#include "Application/Components/Render/ModelComponent.h"
#include "Application/Components/Movement/DesiredVelocityComponent.h"
#include "Application/Components/Weapon/Projectile/AlignToVelocityComponent.h"
#include "Application/Components/Boid/Spatial/BoidSpatialComponent.h"
#include "Application/Components/Boid/Spatial/BoidSpatialSteeringParamsComponent.h"

#include <ctime>
#include <format>

namespace App::Object
{
	namespace
	{
		// 書き出す先(作業ディレクトリからの相対)
		constexpr const char* REPORT_FILE_PATH = "ECSBenchmarkReport.txt";

		// インスペクターの増減ボタンの幅
		constexpr int FISH_NUM_STEPS[] = { 100, 1000, 10000 };

		// 1フレームに足す数の上限(一度に大量に足してフレームが長く止まらないように)
		constexpr uint32_t MAX_SPAWN_PER_FRAME = 10000;

		// 結果に出すシステム(タスク名)。魚が通るものだけ。ModelDrawSystem は内訳の表で使うので最後に置く
		constexpr const char* BENCH_TASK_NAMES[] = {
			"BoidRegisterSpatialSystem",
			"BoidSpatialSteeringSystem",
			"PositionIntegrationSystem",
			"AlignToVelocitySystem",
			"CalcMatrixSystem",
			"ModelDrawSystem",
		};
		constexpr size_t BENCH_TASK_NUM = std::size(BENCH_TASK_NAMES);

		// 表の列名(BENCH_TASK_NAMES と同じ並び)
		constexpr const char* BENCH_TASK_LABELS[] = {
			"Register", "Steering", "PosInteg", "Align", "CalcMat", "ModelDraw",
		};
		static_assert(std::size(BENCH_TASK_LABELS) == BENCH_TASK_NUM);

		// 内訳に出す区間計測(ENGINE_PROFILE_SCOPE の名前)。どれも1フレームに1回通る
		constexpr const char* BREAKDOWN_SCOPE_NAMES[] = {
			"GPUFrameWait",		// 前のフレームの GPU の完了待ち(GPU が詰まっていると伸びる)
			"GfxExecute",		// 描画の CPU 側の全体(下の4つを含む)
			"GfxUpdateBuffer",	// インスタンス・マテリアルを GPU へ写す
			"OpaqueSort",		// 不透明の描画アイテムの並べ替え
			"DrawIndexUpload",	// 描く順のインスタンス番号の表を写す
			"PipelineExecute",	// パスを回してコマンドを記録する
			"Present",			// 画面の切り替え(キューの詰まりで止まることがある)
		};
		constexpr size_t BREAKDOWN_SCOPE_NUM = std::size(BREAKDOWN_SCOPE_NAMES);

		// 表の列名(BREAKDOWN_SCOPE_NAMES と同じ並び)
		constexpr const char* BREAKDOWN_SCOPE_LABELS[] = {
			"GPUWait", "GfxExec", "UpBuffer", "Sort", "UpIndex", "Pipeline", "Present",
		};
		static_assert(std::size(BREAKDOWN_SCOPE_LABELS) == BREAKDOWN_SCOPE_NUM);

		// 積み込みの区間の列名(ESubmitSection と同じ並び)
		constexpr const char* SUBMIT_SECTION_LABELS[] = {
			"ModelGet", "Fetch", "Transform", "PSOReq", "Material", "Instance", "AddItem",
		};
		static_assert(std::size(SUBMIT_SECTION_LABELS) == static_cast<size_t>(Engine::Graphics::ESubmitSection::Num));

		// 60FPS の1フレーム(ms)。少しの揺れは許す
		constexpr double FRAME_MS_60FPS = 1000.0 / 60.0;
		constexpr double FRAME_MS_60FPS_TOLERANCE = 0.5;

		// 表示用のフレーム時間をなだらかにする割合(新しい値の重み)
		constexpr double SMOOTH_FRAME_RATE = 0.05;

		// 1群の匹数の上下限
		constexpr int MIN_FISH_PER_GROUP = 1;
		constexpr int MAX_FISH_PER_GROUP = 10000;

		// エンティティの上限に対して残しておく数(シーンのカメラなど)
		constexpr uint32_t ENTITY_MARGIN = 1000;

		// 乱数(xorshift32)。[0,1) を返す
		float Random01(uint32_t& a_state)
		{
			a_state ^= a_state << 13;
			a_state ^= a_state >> 17;
			a_state ^= a_state << 5;
			return static_cast<float>(a_state & 0x00FFFFFFu) / static_cast<float>(0x01000000u);
		}

		// 半径 a_radius の球の中の一様でない乱数の点(見た目用なので偏りは気にしない)
		Math::Vector3 RandomInSphere(uint32_t& a_state, float a_radius)
		{
			const Math::Vector3 _dir(Random01(a_state) * 2.0f - 1.0f, Random01(a_state) * 2.0f - 1.0f, Random01(a_state) * 2.0f - 1.0f);
			return _dir * a_radius;
		}

		// 色相(0〜1)から鮮やかな色を作る
		Math::Color HueToColor(float a_hue)
		{
			const float _h = a_hue * 6.0f;
			const float _r = std::clamp(std::fabs(_h - 3.0f) - 1.0f, 0.0f, 1.0f);
			const float _g = std::clamp(2.0f - std::fabs(_h - 2.0f), 0.0f, 1.0f);
			const float _b = std::clamp(2.0f - std::fabs(_h - 4.0f), 0.0f, 1.0f);
			return Math::Color(0.2f + 0.8f * _r, 0.2f + 0.8f * _g, 0.2f + 0.8f * _b, 1.0f);
		}

		// 経過時間(ms)
		double ElapsedMs(std::chrono::steady_clock::time_point a_begin, std::chrono::steady_clock::time_point a_end)
		{
			return std::chrono::duration<double, std::milli>(a_end - a_begin).count();
		}

		// シグネチャへ型を立てる
		template<typename... Comps>
		Engine::ECS::Signature MakeSignature(Engine::ECS::World& a_world)
		{
			Engine::ECS::Signature _sig = {};
			(_sig.set(a_world.GetCompTypeID<Comps>()), ...);
			return _sig;
		}
	}

	ECSBenchmark::ECSBenchmark()
	{}

	ECSBenchmark::~ECSBenchmark()
	{
		// 受け口を差し込んだまま消えないように(積み込み口はもう無いかもしれないので触らない)
		m_pHookedSubmitter = nullptr;
		RestoreProfileHooks();
	}

	//======================================================================================
	// 更新
	//======================================================================================
	void ECSBenchmark::Update(Engine::GameObject::ObjectContext& a_context)
	{
		if (!a_context.pWorld) return;
		auto& _world = *a_context.pWorld;

		// プロファイラは起動設定に関係なく付ける(付けないと計測のフックが呼ばれない)
		if (!m_isProfilerEnabled)
		{
			_world.EnableProfiler();
			m_isProfilerEnabled = true;
		}

		// フレームの間隔 : 前回の更新からの時間(描画と FPS の上限の待ちを含む)
		const auto _now = std::chrono::steady_clock::now();
		const double _frameMs = m_hasLastUpdateTime ? ElapsedMs(m_lastUpdateTime, _now) : 0.0;
		m_lastUpdateTime = _now;
		m_hasLastUpdateTime = true;

		if (_frameMs > 0.0)
		{
			m_smoothFrameMs = (m_smoothFrameMs > 0.0) ? m_smoothFrameMs + (_frameMs - m_smoothFrameMs) * SMOOTH_FRAME_RATE : _frameMs;
		}

		if (m_state == EState::Breakdown) m_breakdownFrameCount++;

		if (m_state == EState::Measure && _frameMs > 0.0)
		{
			m_frameMsSum += _frameMs;
			m_frameMsMax = (std::max)(m_frameMsMax, _frameMs);
			m_frameCount++;
		}

		m_stateTime += a_context.dt;

		switch (m_state)
		{
		case EState::Idle:		ApplyTargetFishNum(_world);	break;
		case EState::Settle:	UpdateSettle(a_context);	break;
		case EState::Measure:	UpdateMeasure(a_context);	break;
		case EState::Breakdown:	UpdateBreakdown(a_context);	break;
		}
	}

	void ECSBenchmark::Release(Engine::GameObject::ObjectContext& a_context)
	{
		// 差し込んだ受け口を外す
		RestoreProfileHooks();

		// 書き出していない結果を残す
		if (!m_isReportWritten) WriteReport(a_context);

		BaseObject::Release(a_context);
	}

	//======================================================================================
	// 魚の出し入れ
	//======================================================================================
	void ECSBenchmark::ApplyTargetFishNum(Engine::ECS::World& a_world)
	{
		const uint32_t _targetNum = (std::min)(static_cast<uint32_t>((std::max)(m_targetFishNum, 0)), GetMaxFishNum());
		const uint32_t _fishNum = static_cast<uint32_t>(m_fishVec.size());

		if (_fishNum < _targetNum)
		{
			AddFish(a_world, (std::min)(_targetNum - _fishNum, MAX_SPAWN_PER_FRAME));
		}
		else if (_fishNum > _targetNum)
		{
			RemoveFish(a_world, _fishNum - _targetNum);
		}
	}

	void ECSBenchmark::AddFish(Engine::ECS::World& a_world, uint32_t a_fishNum)
	{
		using namespace App::Component;

		// ボイド単体
		const Engine::ECS::Signature _fishSig = MakeSignature<
			LocalTransformComponent,
			WorldMatrixComponent,
			ModelComponent,
			DesiredVelocityComponent,
			AlignToVelocityComponent,
			BoidSpatialComponent,
			BoidSpatialSteeringParamsComponent,
			Engine::ECS::TransientTag>(a_world);

		const uint32_t _fishPerGroup = static_cast<uint32_t>(std::clamp(m_fishPerGroup, MIN_FISH_PER_GROUP, MAX_FISH_PER_GROUP));
		const float _height = m_areaRadius * 0.3f;

		for (uint32_t _i = 0; _i < a_fishNum; ++_i)
		{
			// 群れの区切り : 中心と色を選び直す(横 ±m_areaRadius・高さ 2〜2+0.6倍)
			if (m_fishVec.empty() || m_groupFishCount >= _fishPerGroup)
			{
				m_groupCenter = Math::Vector3(
					(Random01(m_randomState) * 2.0f - 1.0f) * m_areaRadius,
					(Random01(m_randomState) * 2.0f - 1.0f) * _height + _height + 2.0f,
					(Random01(m_randomState) * 2.0f - 1.0f) * m_areaRadius);
				m_groupColor = HueToColor(Random01(m_randomState));
				m_groupFishCount = 0;
			}

			const Engine::ECS::Entity _fish = a_world.CreateEntity(_fishSig);
			if (_fish == Engine::ECS::Limits::INVALID_ENTITY)
			{
				// エンティティの上限。今の数で止める
				m_targetFishNum = static_cast<int>(m_fishVec.size());
				return;
			}
			m_fishVec.push_back(_fish);
			m_groupFishCount++;

			LocalTransformComponent& _trs = *a_world.RefData<LocalTransformComponent>(_fish);
			_trs.pos = m_groupCenter + RandomInSphere(m_randomState, m_spawnRadius);
			_trs.scale = Math::Vector3(m_fishScale, m_fishScale * 0.5f, m_fishScale * 1.6f);	// 進む向き(Z)へ細長く
			_trs.isDirty = true;

			ModelComponent& _model = *a_world.RefData<ModelComponent>(_fish);
			_model.modelGUID = m_fishModelGUID;
			_model.colorScale = m_groupColor;
			a_world.RefData<DesiredVelocityComponent>(_fish)->value = RandomInSphere(m_randomState, m_fishSpeed * 0.5f);

			// ボイドパラメーター設定
			BoidSpatialSteeringParamsComponent& _params = *a_world.RefData<BoidSpatialSteeringParamsComponent>(_fish);
			_params.minSpeed = 2;
			_params.maxSpeed = 5;

			// セルの一辺(SetupWorldResources の Init で 4m)= neighborDistance なので、まわり1セルで足りる
			_params.gridRadius = 1;
			_params.maxSteeringForce = 5;

			// 近傍判定 : 魚は体長 0.8m(FishScale 0.25)。分離は体長の1〜2倍、近傍は3〜5倍
			_params.separationDistance = 2.0f;
			_params.separationWeight = 2.5f;

			_params.neighborDistance = 4.0f;
			_params.alignmentWeight = 1.0f;

			_params.cohesionWeight = 1.0f;

			// 境界の手前 15m から曲げ始めて、壁でいきなり折り返さないようにする
			_params.margin = 15.0f;
			_params.boundaryWeight = 10.0f;
		}
	}

	void ECSBenchmark::RemoveFish(Engine::ECS::World& a_world, uint32_t a_fishNum)
	{
		const uint32_t _removeNum = (std::min)(a_fishNum, static_cast<uint32_t>(m_fishVec.size()));
		for (uint32_t _i = 0; _i < _removeNum; ++_i)
		{
			a_world.ReserveReleaseEntity(m_fishVec.back());
			m_fishVec.pop_back();
		}

		// 消した分だけ今の群れも減る(群れの途中で止まったら、次に足すときは新しい群れから)
		m_groupFishCount = (std::numeric_limits<uint32_t>::max)();
	}

	uint32_t ECSBenchmark::GetMaxFishNum()
	{
		return Engine::ECS::Limits::MAX_ENTITIES - ENTITY_MARGIN;
	}

	void ECSBenchmark::SetTargetFishNum(int64_t a_num)
	{
		m_targetFishNum = static_cast<int>(std::clamp<int64_t>(a_num, 0, static_cast<int64_t>(GetMaxFishNum())));
	}

	//======================================================================================
	// 計測
	//======================================================================================
	void ECSBenchmark::BeginMeasure()
	{
		m_state = EState::Settle;
		m_stateTime = 0.0f;
	}

	void ECSBenchmark::UpdateSettle(Engine::GameObject::ObjectContext& a_context)
	{
		// 全員が動き出す(ActiveTag まで進む)まで待つ。モデルの読み込み待ちもここに入る
		if (a_context.pWorld->GetPendingStartCount() > 0)
		{
			m_stateTime = 0.0f;
			return;
		}
		if (m_stateTime < m_warmupSec) return;

		// ここまでの記録(生成と初期化の引っ越し)を捨ててから測る
		if (Engine::ECS::ECSWorldProfiler* _pProfiler = a_context.pWorld->RefProfiler())
		{
			_pProfiler->ResetTaskTimings();
		}
		m_frameMsSum = 0.0;
		m_frameMsMax = 0.0;
		m_frameCount = 0;

		m_state = EState::Measure;
		m_stateTime = 0.0f;
	}

	void ECSBenchmark::UpdateMeasure(Engine::GameObject::ObjectContext& a_context)
	{
		if (m_stateTime < m_measureSec) return;

		FinishMeasure(a_context);

		if (m_breakdownSec > 0.0f)
		{
			// 途中で落ちても残るよう、ここで一度書いておく
			WriteReport(a_context);
			BeginBreakdown(a_context);
			return;
		}
		EndMeasure(a_context);
	}

	void ECSBenchmark::UpdateBreakdown(Engine::GameObject::ObjectContext& a_context)
	{
		if (m_stateTime < m_breakdownSec) return;

		FinishBreakdown(a_context);
		EndMeasure(a_context);
	}

	void ECSBenchmark::EndMeasure(Engine::GameObject::ObjectContext& a_context)
	{
		m_state = EState::Idle;
		m_stateTime = 0.0f;
		WriteReport(a_context);
	}

	//======================================================================================
	// 内訳の計測
	//--------------------------------------------------------------------------------------
	// 区間計測の受け口(g_profileCallback)は1つしか無いので、前のもの(エディターのプロファイラ)を
	// 控えて、こちらで受けた後にそのまま渡す。終わったら控えたものへ戻す
	//======================================================================================
	void ECSBenchmark::BeginBreakdown(Engine::GameObject::ObjectContext& a_context)
	{
		// ECS 側の記録も取り直す(数えながらの ModelDrawSystem の時間を見る)
		if (Engine::ECS::ECSWorldProfiler* _pProfiler = a_context.pWorld->RefProfiler())
		{
			_pProfiler->ResetTaskTimings();
		}

		// 積み込みの区間
		m_pHookedSubmitter = nullptr;
		if (a_context.pServices && a_context.pServices->pGraphicsEngine)
		{
			m_pHookedSubmitter = a_context.pServices->pGraphicsEngine->RefDrawSubmitter();
		}
		if (m_pHookedSubmitter)
		{
			m_pHookedSubmitter->ResetTiming();
			m_pHookedSubmitter->SetTimingEnabled(true);
		}

		// 区間計測の受け口
		if (!m_isProfileHooked)
		{
			m_spScopeCollector = std::make_shared<ScopeCollector>();
			m_prevProfileCallback = Core::Debug::g_profileCallback;

			std::shared_ptr<ScopeCollector> _spCollector = m_spScopeCollector;
			Core::Debug::ProfileCallback _prev = m_prevProfileCallback;
			Core::Debug::SetProfileCallback(
				[_spCollector, _prev](const Core::Debug::ProfileResult& a_result)
				{
					{
						std::lock_guard<std::mutex> _lock(_spCollector->mutex);
						_spCollector->msMap[a_result.name] += a_result.ms;
					}
					if (_prev) _prev(a_result);
				}
			);
			m_isProfileHooked = true;
		}

		m_breakdownBeginTick = __rdtsc();
		m_breakdownBeginTime = std::chrono::steady_clock::now();
		m_breakdownFrameCount = 0;

		m_state = EState::Breakdown;
		m_stateTime = 0.0f;
	}

	void ECSBenchmark::FinishBreakdown(Engine::GameObject::ObjectContext& a_context)
	{
		const uint64_t _endTick = __rdtsc();
		const auto _endTime = std::chrono::steady_clock::now();

		MeasureResult& _result = m_resultVec.back();
		_result.breakdownFrameNum = m_breakdownFrameCount;
		_result.submitSectionMsVec.assign(static_cast<size_t>(Engine::Graphics::ESubmitSection::Num), 0.0);
		_result.scopeMsVec.assign(BREAKDOWN_SCOPE_NUM, 0.0);

		const double _frames = static_cast<double>((std::max)(m_breakdownFrameCount, uint64_t(1)));

		// カウンターの1ms あたりの数 : 同じ区間を時計とカウンターの両方で測って割る
		const double _elapsedMs = ElapsedMs(m_breakdownBeginTime, _endTime);
		const double _ticksPerMs = (_elapsedMs > 0.0) ? static_cast<double>(_endTick - m_breakdownBeginTick) / _elapsedMs : 0.0;

		if (m_pHookedSubmitter && _ticksPerMs > 0.0)
		{
			const Engine::Graphics::SubmitTiming& _timing = m_pHookedSubmitter->GetTiming();
			for (size_t _i = 0; _i < _timing.ticks.size(); ++_i)
			{
				_result.submitSectionMsVec[_i] = static_cast<double>(_timing.ticks[_i]) / _ticksPerMs / _frames;
			}
			_result.submitItemNum = static_cast<double>(_timing.itemCount) / _frames;
		}

		if (m_spScopeCollector)
		{
			std::lock_guard<std::mutex> _lock(m_spScopeCollector->mutex);
			for (size_t _i = 0; _i < BREAKDOWN_SCOPE_NUM; ++_i)
			{
				const auto _it = m_spScopeCollector->msMap.find(BREAKDOWN_SCOPE_NAMES[_i]);
				if (_it != m_spScopeCollector->msMap.end()) _result.scopeMsVec[_i] = _it->second / _frames;
			}
		}

		// 数えながらの ModelDrawSystem(ECS 側の記録はフレーム数を Update フェーズの回数で数える)
		if (Engine::ECS::ECSWorldProfiler* _pProfiler = a_context.pWorld->RefProfiler())
		{
			_pProfiler->Capture();
			const Engine::ECS::ECSWorldSnapshot& _snapshot = _pProfiler->GetSnapshot();
			uint64_t _ecsFrames = 0;
			for (const Engine::ECS::ECSPhaseTimeProfile& _phase : _snapshot.phaseTimes)
			{
				if (_phase.phase == Engine::ECS::ESystemPhase::Update) _ecsFrames = _phase.callCount;
			}
			if (_ecsFrames > 0)
			{
				for (const Engine::ECS::ECSSystemTaskProfile& _task : _snapshot.systemTasks)
				{
					if (_task.name == "ModelDrawSystem") _result.modelDrawTimedMs += _task.totalMs / static_cast<double>(_ecsFrames);
				}
			}
		}

		RestoreProfileHooks();
	}

	void ECSBenchmark::RestoreProfileHooks()
	{
		if (m_pHookedSubmitter)
		{
			m_pHookedSubmitter->SetTimingEnabled(false);
			m_pHookedSubmitter = nullptr;
		}

		if (m_isProfileHooked)
		{
			Core::Debug::SetProfileCallback(m_prevProfileCallback);
			m_prevProfileCallback = nullptr;
			m_isProfileHooked = false;
		}
		m_spScopeCollector = nullptr;
	}

	//======================================================================================
	// 計測の締め
	//--------------------------------------------------------------------------------------
	// フレーム数は Update フェーズの回数で数える(プロファイラの WriteReport と同じ)。
	// フェーズの時間はメインスレッドから見た実時間、タスクの時間は Job なら全バッチの CPU 時間の合計
	//======================================================================================
	void ECSBenchmark::FinishMeasure(Engine::GameObject::ObjectContext& a_context)
	{
		auto& _world = *a_context.pWorld;

		MeasureResult _result = {};
		_result.fishNum    = static_cast<uint32_t>(m_fishVec.size());
		_result.entityNum  = _world.GetAliveEntityCount();
		_result.avgFrameMs = (m_frameCount > 0) ? m_frameMsSum / static_cast<double>(m_frameCount) : 0.0;
		_result.maxFrameMs = m_frameMsMax;
		_result.taskVec.resize(BENCH_TASK_NUM);

		Engine::ECS::ECSWorldProfiler* _pProfiler = _world.RefProfiler();
		if (_pProfiler)
		{
			_pProfiler->Capture();
			const Engine::ECS::ECSWorldSnapshot& _snapshot = _pProfiler->GetSnapshot();

			_result.chunkNum = _snapshot.memory.usedChunkCount;

			for (const Engine::ECS::ECSPhaseTimeProfile& _phase : _snapshot.phaseTimes)
			{
				if (_phase.phase == Engine::ECS::ESystemPhase::Update) _result.frameNum = _phase.callCount;
			}

			if (_result.frameNum > 0)
			{
				const double _frames = static_cast<double>(_result.frameNum);
				for (const Engine::ECS::ECSPhaseTimeProfile& _phase : _snapshot.phaseTimes)
				{
					const double _ms = _phase.totalMs / _frames;
					_result.ecsMs += _ms;

					switch (_phase.phase)
					{
					case Engine::ECS::ESystemPhase::PreDraw:
					case Engine::ECS::ESystemPhase::Draw:
					case Engine::ECS::ESystemPhase::PostDraw:
						_result.drawMs += _ms;
						break;
					case Engine::ECS::ESystemPhase::Input:
					case Engine::ECS::ESystemPhase::PreUpdate:
					case Engine::ECS::ESystemPhase::Update:
					case Engine::ECS::ESystemPhase::Physics:
					case Engine::ECS::ESystemPhase::Animation:
					case Engine::ECS::ESystemPhase::Camera:
					case Engine::ECS::ESystemPhase::PostUpdate:
						_result.simMs += _ms;
						break;
					default:
						break;
					}
				}

				for (const Engine::ECS::ECSSystemTaskProfile& _task : _snapshot.systemTasks)
				{
					for (size_t _i = 0; _i < BENCH_TASK_NUM; ++_i)
					{
						if (_task.name != BENCH_TASK_NAMES[_i]) continue;
						_result.taskVec[_i].ms += _task.totalMs / _frames;
						_result.taskVec[_i].isJob = _task.isJob;
					}
				}
			}
		}

		m_resultVec.push_back(std::move(_result));
		m_isReportWritten = false;
	}

	//======================================================================================
	// 書き出し
	//======================================================================================
	void ECSBenchmark::WriteReport(const Engine::GameObject::ObjectContext& a_context)
	{
		std::ofstream _file(REPORT_FILE_PATH, std::ios::out | std::ios::trunc);
		if (!_file.is_open()) return;

		const std::time_t _nowTime = std::time(nullptr);
		std::tm _local = {};
		localtime_s(&_local, &_nowTime);
		char _dateBuf[64] = {};
		std::strftime(_dateBuf, sizeof(_dateBuf), "%Y-%m-%d %H:%M:%S", &_local);

#ifdef _DEBUG
		const char* _configName = "Debug";
#else
		const char* _configName = "Release";
#endif

		uint32_t _workerNum = 0;
		if (a_context.pServices && a_context.pServices->pJobSystem) _workerNum = a_context.pServices->pJobSystem->GetWorkerCount();

		std::string _out = std::format("# ECS 負荷テスト(魚群・空間分割のボイド) {} / {}\n", _dateBuf, _configName);
		_out += std::format("論理コア {} / Job のワーカー {} / 1回の計測 {:.1f} 秒\n",
			std::thread::hardware_concurrency(), _workerNum, m_measureSec);
		_out += "フレームは FPS の上限(EngineData の fpsRate)で頭打ちになる。余力は ECS の列で見る\n";
		_out += "ECS = ECS の全フェーズの実時間(Job の待ちを含む) / Sim = うち PreUpdate〜PostUpdate / Draw = うち描画への積み込み\n";
		_out += "システムの列は1フレームあたり ms。Job は全ワーカーの CPU 時間の合計(実時間はこれをワーカー数で割った程度)\n";
		_out += "行は計測した順(匹数はインスペクターで変えたもの)\n\n";

		// 表
		_out += std::format("{:>7} {:>8} {:>8} {:>8} {:>6} {:>7} {:>7} {:>7}",
			"匹数", "チャンク", "Frame", "FrameMax", "FPS", "ECS", "Sim", "Draw");
		for (const char* _label : BENCH_TASK_LABELS) _out += std::format(" {:>9}", _label);
		_out += "\n";

		uint32_t _max60FpsNum = 0;
		for (const MeasureResult& _result : m_resultVec)
		{
			const double _fps = (_result.avgFrameMs > 0.0) ? 1000.0 / _result.avgFrameMs : 0.0;

			_out += std::format("{:>7} {:>8} {:>8.2f} {:>8.2f} {:>6.1f} {:>7.2f} {:>7.2f} {:>7.2f}",
				_result.fishNum, _result.chunkNum,
				_result.avgFrameMs, _result.maxFrameMs, _fps, _result.ecsMs, _result.simMs, _result.drawMs);
			for (const TaskResult& _task : _result.taskVec) _out += std::format(" {:>9.3f}", _task.ms);
			_out += "\n";

			if (_result.avgFrameMs <= FRAME_MS_60FPS + FRAME_MS_60FPS_TOLERANCE) _max60FpsNum = (std::max)(_max60FpsNum, _result.fishNum);
		}

		// Job かどうか
		if (!m_resultVec.empty())
		{
			_out += "\n実行のされ方 :";
			for (size_t _i = 0; _i < BENCH_TASK_NUM; ++_i)
			{
				_out += std::format(" {}={}", BENCH_TASK_LABELS[_i], m_resultVec.back().taskVec[_i].isJob ? "Job" : "Main");
			}
			_out += "\n";
		}

		_out += std::format("\n測った中で 60FPS({:.1f}ms)を保てた最大 : {} 匹\n", FRAME_MS_60FPS, _max60FpsNum);

		//------------------------------------------------------------------------------
		// 内訳
		//------------------------------------------------------------------------------
		_out += std::format("\n## 内訳(1フレームあたり ms。計測とは別に {:.1f} 秒、区間を数えながら測った値)\n", m_breakdownSec);
		_out += "ModelDraw = 上の表の ModelDrawSystem(数えない) / Timed = 数えながらの ModelDrawSystem(差が数える重さ)\n";
		_out += "ModelGet〜AddItem = SubmitModel の区間(__rdtsc の積算)。Other = Timed から区間の合計を引いた残り(ECS の反復・呼び出し・数える重さ)\n";
		_out += "GPUWait〜Present = フレームに1回の処理(ENGINE_PROFILE_SCOPE)。GfxExec は UpBuffer / Sort / UpIndex / Pipeline を含む\n";
		_out += "GPUWait が伸びているなら GPU 側が間に合っていない(CPU は待っているだけ)\n\n";

		_out += std::format("{:>7} {:>9} {:>8} {:>9}", "匹数", "ModelDraw", "Timed", "Items");
		for (const char* _label : SUBMIT_SECTION_LABELS) _out += std::format(" {:>9}", _label);
		_out += std::format(" {:>8}", "Other");
		for (const char* _label : BREAKDOWN_SCOPE_LABELS) _out += std::format(" {:>8}", _label);
		_out += "\n";

		for (const MeasureResult& _result : m_resultVec)
		{
			if (_result.breakdownFrameNum == 0) continue;

			const double _modelDrawMs = _result.taskVec.empty() ? 0.0 : _result.taskVec.back().ms;
			_out += std::format("{:>7} {:>9.3f} {:>8.3f} {:>9.0f}", _result.fishNum, _modelDrawMs, _result.modelDrawTimedMs, _result.submitItemNum);

			double _sectionSum = 0.0;
			for (const double _ms : _result.submitSectionMsVec)
			{
				_out += std::format(" {:>9.3f}", _ms);
				_sectionSum += _ms;
			}
			_out += std::format(" {:>8.3f}", _result.modelDrawTimedMs - _sectionSum);

			for (const double _ms : _result.scopeMsVec) _out += std::format(" {:>8.3f}", _ms);
			_out += "\n";
		}
		if (m_state != EState::Idle) _out += "(計測の途中)\n";

		_file << _out;
		m_isReportWritten = (m_state == EState::Idle);
	}

	//======================================================================================
	// 保存・エディター
	//======================================================================================
	void ECSBenchmark::Archive(Engine::Persistence::Archive& a_ar, Engine::GameObject::ObjectContext& /*a_context*/)
	{
		a_ar.GUIDField("FishModelGUID", m_fishModelGUID);
		a_ar.Field("TargetFishNum", m_targetFishNum);
		a_ar.Field("FishPerGroup", m_fishPerGroup);
		a_ar.Field("WarmupSec", m_warmupSec);
		a_ar.Field("MeasureSec", m_measureSec);
		a_ar.Field("BreakdownSec", m_breakdownSec);
		a_ar.Field("AreaRadius", m_areaRadius);
		a_ar.Field("SpawnRadius", m_spawnRadius);
		a_ar.Field("FishScale", m_fishScale);
		a_ar.Field("FishSpeed", m_fishSpeed);
	}

	void ECSBenchmark::DrawInspector(Engine::GameObject::ObjectContext& a_context)
	{
		if (!a_context.pServices) return;

		//------------------------------------------------------------------------------
		// 出す数
		//------------------------------------------------------------------------------
		Engine::EditorField::Header("出す数");
		const bool _isMeasuring = (m_state != EState::Idle);

		int _targetNum = m_targetFishNum;
		if (Engine::EditorField::Field("Target Fish", _targetNum, 10.0f, 0, static_cast<int>(GetMaxFishNum())))
		{
			SetTargetFishNum(_targetNum);
		}
		Engine::EditorField::Tooltip("出す数。増やせば足し、減らせば新しく出したものから消す(1フレームに足すのは %u 匹まで)", MAX_SPAWN_PER_FRAME);

		// 減らすボタン(大きい幅から)・増やすボタン(小さい幅から)
		bool _isFirstButton = true;
		for (auto _it = std::rbegin(FISH_NUM_STEPS); _it != std::rend(FISH_NUM_STEPS); ++_it)
		{
			if (!_isFirstButton) Engine::EditorField::SameLine();
			_isFirstButton = false;
			if (Engine::EditorField::Button(std::format("-{}", *_it).c_str())) SetTargetFishNum(static_cast<int64_t>(m_targetFishNum) - *_it);
		}
		for (const int _step : FISH_NUM_STEPS)
		{
			Engine::EditorField::SameLine();
			if (Engine::EditorField::Button(std::format("+{}", _step).c_str())) SetTargetFishNum(static_cast<int64_t>(m_targetFishNum) + _step);
		}
		if (Engine::EditorField::Button("0")) SetTargetFishNum(0);

		Engine::EditorField::Value("Fish", "%zu / %d%s", m_fishVec.size(), m_targetFishNum, _isMeasuring ? "(計測が終わったら反映)" : "");
		Engine::EditorField::Value("Frame", "%.2f ms (%.1f FPS)", m_smoothFrameMs, (m_smoothFrameMs > 0.0) ? 1000.0 / m_smoothFrameMs : 0.0);

		//------------------------------------------------------------------------------
		// 計測
		//------------------------------------------------------------------------------
		Engine::EditorField::Header("計測");
		if (!_isMeasuring)
		{
			if (Engine::EditorField::Button("今の数で測る")) BeginMeasure();
			Engine::EditorField::Tooltip("動き出すまで待ち、慣らしてから測る。結果は ECSBenchmarkReport.txt に足していく");
		}
		else
		{
			Engine::EditorField::Value("State", "%s (%.1f 秒)", std::string(magic_enum::enum_name(m_state)).c_str(), m_stateTime);
		}
		Engine::EditorField::Field("Warmup", m_warmupSec, 0.1f, 0.0f, 60.0f);
		Engine::EditorField::Field("Measure", m_measureSec, 0.1f, 0.1f, 60.0f);
		Engine::EditorField::Field("Breakdown", m_breakdownSec, 0.1f, 0.0f, 60.0f);
		Engine::EditorField::Tooltip("計測の後に、区間を数えながら内訳を測る長さ。0 なら測らない");

		//------------------------------------------------------------------------------
		// 魚
		//------------------------------------------------------------------------------
		Engine::EditorField::Header("魚");
		Engine::EditorField::AssetField(*a_context.pServices, "Fish Model", Engine::Resource::EAssetType::Model, m_fishModelGUID);
		Engine::EditorField::Field("Fish Per Group", m_fishPerGroup, 1.0f, MIN_FISH_PER_GROUP, MAX_FISH_PER_GROUP);
		Engine::EditorField::Tooltip("同じ色・同じ場所のまわりへ出す数。見分けるためだけで、動きには関係しない");
		Engine::EditorField::Field("Area Radius", m_areaRadius, 0.5f, 1.0f, 1000.0f);
		Engine::EditorField::Field("Spawn Radius", m_spawnRadius, 0.1f, 0.0f, 100.0f);
		Engine::EditorField::Field("Fish Scale", m_fishScale, 0.01f, 0.01f, 10.0f);
		Engine::EditorField::Field("Fish Speed", m_fishSpeed, 0.1f, 0.1f, 100.0f);
		Engine::EditorField::Tooltip("出したときの速さの目安。泳ぐ速さはボイドの設定(最低 2・最高 5 m/秒)で決まる");

		//------------------------------------------------------------------------------
		// 結果
		//------------------------------------------------------------------------------
		Engine::EditorField::Header("結果");
		for (const MeasureResult& _result : m_resultVec)
		{
			Engine::EditorField::Value(std::to_string(_result.fishNum).c_str(), "frame %.2f ms / ECS %.2f ms", _result.avgFrameMs, _result.ecsMs);
		}
	}
}
