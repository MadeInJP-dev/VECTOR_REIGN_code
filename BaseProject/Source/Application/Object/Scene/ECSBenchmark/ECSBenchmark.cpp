#include "ECSBenchmark.h"

#include "Engine/ECS/Schedule/SystemContext.h"	// ObjectContext が運ぶサービス群
#include "Engine/ECS/World/World.h"
#include "Engine/ECS/World/Profiler/ECSWorldProfiler.h"
#include "Engine/ECS/Components/TransientTag.h"
#include "Engine/JobSystem/JobSystem.h"
#include "Engine/EditorField/EditorField.h"
#include "Engine/MainEngine.h"
#include "Engine/Graphics/GraphicsEngine.h"
#include "Engine/Graphics/Frame/DrawSubmitter/DrawSubmitter.h"

#include "Application/Components/Transform/LocalTransformComponent.h"
#include "Application/Components/Transform/WorldMatrixComponent.h"
#include "Application/Components/Render/ModelComponent.h"
#include "Application/Components/Movement/DesiredVelocityComponent.h"
#include "Application/Components/Movement/MovementParamsComponent.h"
#include "Application/Components/Camera/FollowTargetComponent.h"
#include "Application/Components/Weapon/Projectile/AlignToVelocityComponent.h"
#include "Application/Components/Boid/BoidSteeringParamsComponent.h"
#include "Application/Components/Boid/BoidMembershipComponent.h"
#include "Application/Components/Boid/BoidTargetComponent.h"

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

		// 段ごとの魚の数。m_maxFishNum を超える段は飛ばす
		constexpr uint32_t STAGE_FISH_NUMS[] = {
			500, 1000, 2000, 4000, 6000, 8000, 10000, 15000, 20000, 30000, 40000, 60000, 80000, 95000,
		};

		// 結果に出すシステム(タスク名)。魚が通るものだけ
		constexpr const char* BENCH_TASK_NAMES[] = {
			"BoidSnapshotSystem",
			"BoidSteeringSystem",
			"FollowLeaderSystem",
			"PositionIntegrationSystem",
			"AlignToVelocitySystem",
			"CalcMatrixSystem",
			"ModelDrawSystem",
		};
		constexpr size_t BENCH_TASK_NUM = std::size(BENCH_TASK_NAMES);

		// 表の列名(BENCH_TASK_NAMES と同じ並び)
		constexpr const char* BENCH_TASK_LABELS[] = {
			"Snapshot", "Steering", "Follow", "PosInteg", "Align", "CalcMat", "ModelDraw",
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

		// 1群の匹数の上下限
		constexpr int MIN_FISH_PER_SCHOOL = 1;
		constexpr int MAX_FISH_PER_SCHOOL = 2000;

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
		RestoreProfileHooks(nullptr);
	}

	//======================================================================================
	// 更新
	//======================================================================================
	void ECSBenchmark::Update(Engine::GameObject::ObjectContext& a_context)
	{
		if (!a_context.pWorld) return;
		auto& _world = *a_context.pWorld;

		// フレームの間隔 : 前回の更新からの時間(描画と FPS の上限の待ちを含む)
		const auto _now = std::chrono::steady_clock::now();
		const double _frameMs = m_hasLastUpdateTime ? ElapsedMs(m_lastUpdateTime, _now) : 0.0;
		m_lastUpdateTime = _now;
		m_hasLastUpdateTime = true;

		if (m_state == EState::Breakdown) m_breakdownFrameCount++;

		if (m_state == EState::Measure && _frameMs > 0.0)
		{
			m_frameMsSum += _frameMs;
			m_frameMsMax = (std::max)(m_frameMsMax, _frameMs);
			m_frameCount++;
		}

		m_stateTime += a_context.dt;

		// 群れの目標地点は毎フレーム動かす(計測中も止めない)
		MoveLeaders(_world, a_context.dt);

		switch (m_state)
		{
		case EState::Wait:		UpdateWait(a_context);		break;
		case EState::Spawn:		UpdateSpawn(a_context);		break;
		case EState::Settle:	UpdateSettle(a_context);	break;
		case EState::Measure:	UpdateMeasure(a_context);	break;
		case EState::Breakdown:	UpdateBreakdown(a_context);	break;
		case EState::Done:		break;
		}
	}

	void ECSBenchmark::UpdateWait(Engine::GameObject::ObjectContext& a_context)
	{
		if (m_stateTime < m_startDelaySec) return;

		// プロファイラは起動設定に関係なく付ける(付けないと計測のフックが呼ばれない)
		a_context.pWorld->EnableProfiler();

		m_state = EState::Spawn;
		m_stateTime = 0.0f;
	}

	void ECSBenchmark::UpdateSpawn(Engine::GameObject::ObjectContext& a_context)
	{
		auto& _world = *a_context.pWorld;

		const uint32_t _targetNum = GetNextStageFishNum();
		if (_targetNum == 0)
		{
			m_state = EState::Done;
			WriteReport(a_context);
			if (m_isQuitOnFinish && a_context.pServices && a_context.pServices->pMainEngine)
			{
				a_context.pServices->pMainEngine->ReserveQuit();
			}
			return;
		}

		// 足す : 群れ単位で、段の匹数に届くまで(最後の群れだけ少ないことがある)
		const uint32_t _fishPerSchool = static_cast<uint32_t>(std::clamp(m_fishPerSchool, MIN_FISH_PER_SCHOOL, MAX_FISH_PER_SCHOOL));
		const uint32_t _beforeNum = m_fishNum;

		const auto _begin = std::chrono::steady_clock::now();
		while (m_fishNum < _targetNum)
		{
			const uint32_t _num = (std::min)(_fishPerSchool, _targetNum - m_fishNum);
			//AddSchool(_world, _num);
			AddSpatialBoids(_world, _num);
		}
		const auto _end = std::chrono::steady_clock::now();

		m_stageSpawnNum = m_fishNum - _beforeNum;
		m_stageSpawnMs = ElapsedMs(_begin, _end);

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

		// 途中で落ちても残るよう、段ごとに書き直す
		WriteReport(a_context);

		if (m_breakdownSec > 0.0f)
		{
			BeginBreakdown(a_context);
			return;
		}
		AdvanceStage(a_context);
	}

	void ECSBenchmark::UpdateBreakdown(Engine::GameObject::ObjectContext& a_context)
	{
		if (m_stateTime < m_breakdownSec) return;

		FinishBreakdown(a_context);
		WriteReport(a_context);
		AdvanceStage(a_context);
	}

	void ECSBenchmark::AdvanceStage(Engine::GameObject::ObjectContext& a_context)
	{
		// 重くなりすぎたら打ち切る
		const StageResult& _result = m_resultVec.back();
		m_stageIndex++;
		if (_result.avgFrameMs > static_cast<double>(m_stopFrameMs) || GetNextStageFishNum() == 0)
		{
			m_state = EState::Done;
			WriteReport(a_context);
			if (m_isQuitOnFinish && a_context.pServices && a_context.pServices->pMainEngine)
			{
				a_context.pServices->pMainEngine->ReserveQuit();
			}
			return;
		}

		m_state = EState::Spawn;
		m_stateTime = 0.0f;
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

		StageResult& _result = m_resultVec.back();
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

		RestoreProfileHooks(&a_context);
	}

	void ECSBenchmark::RestoreProfileHooks(const Engine::GameObject::ObjectContext* /*a_pContext*/)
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

	void ECSBenchmark::Release(Engine::GameObject::ObjectContext& a_context)
	{
		// 差し込んだ受け口を外す
		RestoreProfileHooks(&a_context);

		// 途中で抜けても、測れた段までは残す
		if (!m_resultVec.empty() && !m_isReportWritten) WriteReport(a_context);

		BaseObject::Release(a_context);
	}

	//======================================================================================
	// 群れ
	//======================================================================================
	void ECSBenchmark::AddSchool(Engine::ECS::World& a_world, uint32_t a_fishNum)
	{
		using namespace App::Component;

		// リーダー : 群れの目標地点になるだけの空のエンティティ(FollowLeaderSystem が位置を読む)
		School _school = {};
		_school.phase = Math::Vector3(Random01(m_randomState), Random01(m_randomState), Random01(m_randomState)) * DirectX::XM_2PI;
		_school.freq  = Math::Vector3(0.7f + Random01(m_randomState) * 0.6f, 1.1f + Random01(m_randomState) * 0.8f, 0.5f + Random01(m_randomState) * 0.6f);

		const Engine::ECS::Signature _leaderSig = MakeSignature<LocalTransformComponent, Engine::ECS::TransientTag>(a_world);
		_school.leader = a_world.CreateEntity(_leaderSig);
		if (_school.leader == Engine::ECS::Limits::INVALID_ENTITY)
		{
			// エンティティの上限。数えた分だけ進めて止める
			m_fishNum += a_fishNum;
			return;
		}
		m_schoolVec.push_back(_school);

		// 最初の位置を置いておく(魚をそのまわりへばらまく)
		MoveLeaders(a_world, 0.0f);
		const Math::Vector3 _center = a_world.RefData<LocalTransformComponent>(_school.leader)->pos;

		// 魚 : ゲーム本編のボイドと同じ組み合わせ(当たり判定・死亡などの演出は外す)
		const Engine::ECS::Signature _fishSig = MakeSignature<
			LocalTransformComponent,
			WorldMatrixComponent,
			ModelComponent,
			DesiredVelocityComponent,
			AlignToVelocityComponent,
			FollowTargetComponent,
			BoidSteeringParamsComponent,	// 群れ(BoidMembership)と目標地点(BoidTarget)は Requires で付く
			Engine::ECS::TransientTag>(a_world);

		const Math::Color _color = HueToColor(Random01(m_randomState));

		for (uint32_t _i = 0; _i < a_fishNum; ++_i)
		{
			const Engine::ECS::Entity _fish = a_world.CreateEntity(_fishSig);
			m_fishNum++;
			if (_fish == Engine::ECS::Limits::INVALID_ENTITY) continue;

			LocalTransformComponent& _trs = *a_world.RefData<LocalTransformComponent>(_fish);
			_trs.pos = _center + RandomInSphere(m_randomState, m_spawnRadius);
			_trs.scale = Math::Vector3(m_fishScale, m_fishScale * 0.5f, m_fishScale * 1.6f);	// 進む向き(Z)へ細長く
			_trs.isDirty = true;

			ModelComponent& _model = *a_world.RefData<ModelComponent>(_fish);
			_model.modelGUID = m_fishModelGUID;
			_model.colorScale = _color;

			a_world.RefData<DesiredVelocityComponent>(_fish)->value = RandomInSphere(m_randomState, m_fishSpeed * 0.5f);
			a_world.RefData<FollowTargetComponent>(_fish)->target = _school.leader;
			a_world.RefData<BoidMembershipComponent>(_fish)->platoonID = _school.leader;
			a_world.RefData<BoidTargetComponent>(_fish)->targetPos = _center;

			BoidSteeringParamsComponent& _params = *a_world.RefData<BoidSteeringParamsComponent>(_fish);
			_params.maxSpeed           = m_fishSpeed;
			_params.maxSteeringForce   = m_fishSpeed * 4.0f;
			_params.slowRadius         = 2.0f;
			_params.seekWeight         = 1.0f;
			_params.neighborRadius     = 3.0f;
			_params.separationDistance = 1.2f;
			_params.separationWeight   = 30.0f;
			_params.alignmentWeight    = 1.0f;
			_params.cohesionWeight     = 0.6f;
		}
	}

	void ECSBenchmark::MoveLeaders(Engine::ECS::World& a_world, float a_dt)
	{
		m_leaderTime += a_dt * m_leaderSpeed;

		const float _height = m_areaRadius * 0.3f;
		for (const School& _school : m_schoolVec)
		{
			Component::LocalTransformComponent* _pTrs = a_world.RefData<Component::LocalTransformComponent>(_school.leader);
			if (!_pTrs) continue;

			const float _t = m_leaderTime * DirectX::XM_2PI;
			_pTrs->pos = Math::Vector3(
				std::sin(_t * _school.freq.x + _school.phase.x) * m_areaRadius,
				std::sin(_t * _school.freq.y + _school.phase.y) * _height + _height + 2.0f,
				std::sin(_t * _school.freq.z + _school.phase.z) * m_areaRadius);
			_pTrs->isDirty = true;
		}
	}

	uint32_t ECSBenchmark::GetNextStageFishNum() const
	{
		const uint32_t _maxNum = (std::min)(static_cast<uint32_t>((std::max)(m_maxFishNum, 0)), Engine::ECS::Limits::MAX_ENTITIES - ENTITY_MARGIN);

		for (size_t _i = m_stageIndex; _i < std::size(STAGE_FISH_NUMS); ++_i)
		{
			if (STAGE_FISH_NUMS[_i] <= m_fishNum) continue;
			if (STAGE_FISH_NUMS[_i] > _maxNum) return 0;
			return STAGE_FISH_NUMS[_i];
		}
		return 0;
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

		StageResult _result = {};
		_result.fishNum   = m_fishNum;
		_result.schoolNum = static_cast<uint32_t>(m_schoolVec.size());
		_result.entityNum = _world.GetAliveEntityCount();
		_result.spawnMs   = m_stageSpawnMs;
		_result.spawnNum  = m_stageSpawnNum;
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

		std::string _out = std::format("# ECS 負荷テスト(魚群) {} / {}\n", _dateBuf, _configName);
		_out += std::format("論理コア {} / Job のワーカー {} / 1群 {} 匹(群れの中は総当たり) / 1段の計測 {:.1f} 秒\n",
			std::thread::hardware_concurrency(), _workerNum, m_fishPerSchool, m_measureSec);
		_out += "フレームは FPS の上限(EngineData の fpsRate)で頭打ちになる。余力は ECS の列で見る\n";
		_out += "ECS = ECS の全フェーズの実時間(Job の待ちを含む) / Sim = うち PreUpdate〜PostUpdate / Draw = うち描画への積み込み\n";
		_out += "システムの列は1フレームあたり ms。Job は全ワーカーの CPU 時間の合計(実時間はこれをワーカー数で割った程度)\n\n";

		// 表
		_out += std::format("{:>7} {:>5} {:>8} {:>8} {:>8} {:>6} {:>7} {:>7} {:>7}",
			"匹数", "群れ", "チャンク", "Frame", "FrameMax", "FPS", "ECS", "Sim", "Draw");
		for (const char* _label : BENCH_TASK_LABELS) _out += std::format(" {:>9}", _label);
		_out += std::format(" {:>10}\n", "生成us/体");

		uint32_t _max60FpsNum = 0;
		for (const StageResult& _result : m_resultVec)
		{
			const double _fps = (_result.avgFrameMs > 0.0) ? 1000.0 / _result.avgFrameMs : 0.0;
			const double _spawnUsPerEntity = (_result.spawnNum > 0) ? _result.spawnMs * 1000.0 / static_cast<double>(_result.spawnNum) : 0.0;

			_out += std::format("{:>7} {:>5} {:>8} {:>8.2f} {:>8.2f} {:>6.1f} {:>7.2f} {:>7.2f} {:>7.2f}",
				_result.fishNum, _result.schoolNum, _result.chunkNum,
				_result.avgFrameMs, _result.maxFrameMs, _fps, _result.ecsMs, _result.simMs, _result.drawMs);
			for (const TaskResult& _task : _result.taskVec) _out += std::format(" {:>9.3f}", _task.ms);
			_out += std::format(" {:>10.2f}\n", _spawnUsPerEntity);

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

		_out += std::format("\n60FPS({:.1f}ms)を保てた最大 : {} 匹\n", FRAME_MS_60FPS, _max60FpsNum);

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

		for (const StageResult& _result : m_resultVec)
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
		if (m_state != EState::Done) _out += "(計測の途中)\n";

		_file << _out;
		m_isReportWritten = (m_state == EState::Done);
	}

	void ECSBenchmark::AddSpatialBoids(Engine::ECS::World& a_world, uint32_t a_fishNum)
	{
		using namespace App::Component;

		// 群れの中心 : リーダーが動く範囲(MoveLeaders と同じ横 ±m_areaRadius・高さ 2〜2+0.6倍)へ散らす。
		// m_spawnRadius はシーンに保存された値(TestECS は 6m)が使われるので、中心を散らすのには使わない
		const float _height = m_areaRadius * 0.3f;
		const Math::Vector3 _center(
			(Random01(m_randomState) * 2.0f - 1.0f) * m_areaRadius,
			(Random01(m_randomState) * 2.0f - 1.0f) * _height + _height + 2.0f,
			(Random01(m_randomState) * 2.0f - 1.0f) * m_areaRadius);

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

		// 群れごとにカラー分け
		const Math::Color _color = HueToColor(Random01(m_randomState));

		for (uint32_t _i = 0; _i < a_fishNum; ++_i)
		{
			const Engine::ECS::Entity _fish = a_world.CreateEntity(_fishSig);
			m_fishNum++;
			if (_fish == Engine::ECS::Limits::INVALID_ENTITY) continue;

			LocalTransformComponent& _trs = *a_world.RefData<LocalTransformComponent>(_fish);
			_trs.pos = _center + RandomInSphere(m_randomState, m_spawnRadius);
			_trs.scale = Math::Vector3(m_fishScale, m_fishScale * 0.5f, m_fishScale * 1.6f);	// 進む向き(Z)へ細長く
			_trs.isDirty = true;

			ModelComponent& _model = *a_world.RefData<ModelComponent>(_fish);
			_model.modelGUID = m_fishModelGUID;
			_model.colorScale = _color;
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

	//======================================================================================
	// 保存・エディター
	//======================================================================================
	void ECSBenchmark::Archive(Engine::Persistence::Archive& a_ar, Engine::GameObject::ObjectContext& /*a_context*/)
	{
		a_ar.GUIDField("FishModelGUID", m_fishModelGUID);
		a_ar.Field("FishPerSchool", m_fishPerSchool);
		a_ar.Field("MaxFishNum", m_maxFishNum);
		a_ar.Field("StopFrameMs", m_stopFrameMs);
		a_ar.Field("StartDelaySec", m_startDelaySec);
		a_ar.Field("WarmupSec", m_warmupSec);
		a_ar.Field("MeasureSec", m_measureSec);
		a_ar.Field("BreakdownSec", m_breakdownSec);
		a_ar.Field("IsQuitOnFinish", m_isQuitOnFinish);
		a_ar.Field("AreaRadius", m_areaRadius);
		a_ar.Field("SpawnRadius", m_spawnRadius);
		a_ar.Field("FishScale", m_fishScale);
		a_ar.Field("FishSpeed", m_fishSpeed);
		a_ar.Field("LeaderSpeed", m_leaderSpeed);
	}

	void ECSBenchmark::DrawInspector(Engine::GameObject::ObjectContext& a_context)
	{
		if (!a_context.pServices) return;

		Engine::EditorField::Header("測り方");
		Engine::EditorField::AssetField(*a_context.pServices, "Fish Model", Engine::Resource::EAssetType::Model, m_fishModelGUID);
		Engine::EditorField::Field("Fish Per School", m_fishPerSchool, 1.0f, MIN_FISH_PER_SCHOOL, MAX_FISH_PER_SCHOOL);
		Engine::EditorField::Tooltip("1群の匹数。群れの中は総当たりで近くの魚を探すので、増やすと1匹あたりが重くなる");
		Engine::EditorField::Field("Max Fish", m_maxFishNum, 100.0f, 0, static_cast<int>(Engine::ECS::Limits::MAX_ENTITIES - ENTITY_MARGIN));
		Engine::EditorField::Field("Stop Frame Ms", m_stopFrameMs, 1.0f, 1.0f, 1000.0f);
		Engine::EditorField::Tooltip("平均のフレーム時間がこれを超えた段で打ち切る");
		Engine::EditorField::Field("Start Delay", m_startDelaySec, 0.1f, 0.0f, 60.0f);
		Engine::EditorField::Field("Warmup", m_warmupSec, 0.1f, 0.0f, 60.0f);
		Engine::EditorField::Field("Measure", m_measureSec, 0.1f, 0.1f, 60.0f);
		Engine::EditorField::Field("Breakdown", m_breakdownSec, 0.1f, 0.0f, 60.0f);
		Engine::EditorField::Tooltip("計測の後に、区間を数えながら内訳を測る長さ。0 なら測らない");
		Engine::EditorField::Field("Quit On Finish", m_isQuitOnFinish);

		Engine::EditorField::Header("魚");
		Engine::EditorField::Field("Area Radius", m_areaRadius, 0.5f, 1.0f, 1000.0f);
		Engine::EditorField::Field("Spawn Radius", m_spawnRadius, 0.1f, 0.0f, 100.0f);
		Engine::EditorField::Field("Fish Scale", m_fishScale, 0.01f, 0.01f, 10.0f);
		Engine::EditorField::Field("Fish Speed", m_fishSpeed, 0.1f, 0.1f, 100.0f);
		Engine::EditorField::Field("Leader Speed", m_leaderSpeed, 0.01f, 0.0f, 10.0f);

		Engine::EditorField::Header("結果");
		Engine::EditorField::Value("State", "%s", std::string(magic_enum::enum_name(m_state)).c_str());
		Engine::EditorField::Value("Fish", "%u (%zu schools)", m_fishNum, m_schoolVec.size());
		for (const StageResult& _result : m_resultVec)
		{
			Engine::EditorField::Value(std::to_string(_result.fishNum).c_str(), "frame %.2f ms / ECS %.2f ms", _result.avgFrameMs, _result.ecsMs);
		}
	}
}
