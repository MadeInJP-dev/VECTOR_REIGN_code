#include "BaseScene.h"

#include "Engine/ECS/ECSEngine.h"
#include "Engine/Graphics/Raytracing/DynamicRaytracingData.h"
#include "Engine/Graphics/Animation/AnimatorInstance/AnimatorInstance.h"
#include "Engine/ECS/World/World.h"									// ECS
#include "Engine/Scene/SceneManager/SceneManager.h"					// シーンマネージャー

// コンポーネント
#include "Engine/ECS/Components/GUIDComponent.h"
#include "Engine/ECS/Components/TransientTag.h"
#include "Engine/ECS/World/Profiler/ECSWorldProfiler.h"

// エンジン系
#include "Engine/MainEngine.h"
#include "Engine/Resource/Manager/ResourceManager/ResourceManager.h"
#include "Engine/Resource/Manager/AssetDatabase/AssetDatabase.h"
#include "Engine/Physics/PhysicsWorld.h"
#include "Engine/Input/InputManager/InputManager.h"
#include "Engine/Graphics/GraphicsEngine.h"
#include "Engine/Graphics/DebugDraw/DebugDraw.h"
#include "Engine/Graphics/Raytracing/RayEngine.h"
#include "Engine/Audio/AudioManager.h"
#include "Engine/Time/HangWatchdog/HangWatchdog.h"
#include "Engine/GameObject/ObjectManager/ObjectManager.h"

// アプリ側UIオブジェクト

// リソースマネージャー
#include "Engine/Resource/Manager/ResourceManager/ResourceManager.h"

// 先読みしたエフェクトのパーティクルの GPU プール
#include "Engine/Resource/Data/EffectAsset/EffectAsset.h"
#include "Engine/Resource/Data/Particles/ParticlesAsset.h"
#include "Engine/Graphics/Particle/ParticleBufferManager.h"

namespace Engine::Scene
{
	namespace
	{
		//----------------------------------------------------------------------------------
		// 先読みで届いたエフェクト(とパーティクル)の GPU プールを、ここで作っておく
		//
		// プールはパーティクルの種類ごとにバッファを何本も作り、初期値を詰めて流すので、
		// 1種類で数 ms かかる。作るのが「初めて使われた瞬間」(敵の出現で死亡エフェクトを
		// 取ったときなど)だと、そのフレームが止まる。先読み一覧に載っているものは
		// ロード画面の間に作っておき、ゲーム中は出来上がったプールを使うだけにする。
		// 読めていないものは何もしない(使われるときに作られる)
		//----------------------------------------------------------------------------------
		void WarmUpParticlePools(Resource::ResourceManager& a_resourceManager, const Core::GUID& a_guid)
		{
			auto* _pGraphicsEngine = MainEngine::Instance().RefGraphicsEngine();
			auto* _pParticleManager = _pGraphicsEngine ? _pGraphicsEngine->RefParticleManager() : nullptr;
			if (!_pParticleManager) return;

			if (a_resourceManager.Has<Resource::EffectAsset>(a_guid))
			{
				const auto _effectHandle = a_resourceManager.GetCache<Resource::EffectAsset>(a_guid);
				if (const auto* _pEffect = a_resourceManager.Get(_effectHandle))
				{
					for (const auto& _part : _pEffect->GetParticleParts())
					{
						if (!_part.IsValid()) continue;
						_pParticleManager->CreateParticleDataAsync(_part.particleHandle);
					}
				}
				return;
			}

			if (a_resourceManager.Has<Resource::ParticlesAsset>(a_guid))
			{
				_pParticleManager->CreateParticleDataAsync(a_resourceManager.GetCache<Resource::ParticlesAsset>(a_guid));
			}
		}
	}

	BaseScene::BaseScene()
	{}

	BaseScene::~BaseScene()
	{}

	namespace
	{
		//==================================================================================
		// エンジンの描画が前提にしているリソース
		//----------------------------------------------------------------------------------
		// ゲーム側の登録に任せると、登録を忘れたときに描画の途中で止まる
		//==================================================================================
		void AddEngineResources(Engine::ECS::World& a_world)
		{
			a_world.AddResource<Pool::ItemPool<Graphics::Animation::AnimatorInstance>>();	// アニメーターの実行中のデータ
			a_world.AddResource<Pool::RangePool<Resource::BoneMatrix>>();					// ボーン行列バッファ
			a_world.AddResource<Pool::RangePool<Resource::NodePoseMatrix>>();				// ノードポーズ行列バッファ
			a_world.AddResource<Pool::ItemPool<Graphics::Raytracing::DynamicRaytracingData>>();
			a_world.AddResource<std::vector<Graphics::Raytracing::DynamicRaytracingInitRequest>>();
			a_world.AddResource<Pool::ItemPool<Graphics::Animation::SkinningMeshData>>();

			a_world.RefResource<Pool::RangePool<Resource::BoneMatrix>>().Init(10000);
			a_world.RefResource<Pool::RangePool<Resource::NodePoseMatrix>>().Init(10000);
			a_world.RefResource<Pool::ItemPool<Graphics::Raytracing::DynamicRaytracingData>>().Reserve(100);
			a_world.RefResource<Pool::ItemPool<Graphics::Animation::SkinningMeshData>>().Reserve(100);
		}
	}

	//======================================================================================
	// シーン用ワールドの生成
	//--------------------------------------------------------------------------------------
	// 通常のシーンとエディターのプレビュー用シーンで同じものを使う。詳細はヘッダを参照。
	//======================================================================================
	std::unique_ptr<Engine::ECS::World> CreateSceneWorld(MainEngine& a_engine, bool a_isPreview)
	{
		// サービスは MainEngine::BuildEngineServices が組んだものを写す。
		// 各システムは SystemContext 経由で受け取る
		ECS::ECSEngine* _pECSEngine = a_engine.RefECSEngine();
		std::unique_ptr<Engine::ECS::World> _upWorld = _pECSEngine->CreateWorld(a_engine.GetEngineServices());

		// 物理空間(Jolt)。当たり判定はすべてここ。
		//
		// シーン(ワールド)ごとに1つ持つ。エンジンが1つだけ持つ共有物にすると、
		//   ・ポーズ画面を重ねただけで消すと後ろのゲームの静的コライダーが失われる
		//     (登録は Start の一度きりなので戻らない)
		//   ・エフェクトエディターのプレビューがゲームのコライダーと同じ空間に乗る
		// といった具合に、持ち主が誰なのかを場所ごとに考える必要がある。
		// ワールドと同じ寿命にしておけば、シーンを消せば当たり判定も一緒に消える。
		//
		// ここで足しているのでプレビュー用のワールドにも必ず1つある。
		// システムは a_ctx.pWorld->RefResource<Physics::PhysicsWorld>() で引くこと。
		// PhysicsSystem::Init で先に確保するので、プレビューは小さくしておく
		_upWorld->AddResource<Physics::PhysicsWorld>(
			_upWorld->RefEngineServices()->pPhysicsEngine,
			a_isPreview ? Physics::PhysicsWorldDesc::MakePreview() : Physics::PhysicsWorldDesc{});

		// エンジンの描画が前提にしているリソース
		AddEngineResources(*_upWorld);

		// ゲーム固有のシステムとリソース(何を入れるかはゲーム側の GameModule が決める)
		_pECSEngine->InstallGameModule(*_upWorld);

		return _upWorld;
	}

	void RunWorldUpdate(Engine::ECS::World& a_world, float a_dt)
	{
		using Engine::ECS::ESystemPhase;

		// シーンの初めに一括でエンティティを生成・削除
		// 解放処理と初期化処理も含まれているため、呼び出しはシングルスレッド限定
		// (この中で Start フェーズが走り、コライダーのボディ登録もここで行われる)
		a_world.BeginFrame();

		// 入力フェーズはモードに関わらず毎フレーム回す。
		// プレイモード以外では InputManager が無入力を返すので、入力フェーズの
		// システムが MoveIntent などへ 0 を書き込み続けることになる。
		// ここを止めてしまうと最後に書き込まれた入力がそのまま残り、
		// エディターへ戻ってもプレイヤーが走り続ける(＝入力が残る)。
		a_world.RunSystem(ESystemPhase::Input, a_dt);
		a_world.RunSystem(ESystemPhase::PreUpdate, a_dt);
		a_world.RunSystem(ESystemPhase::Update, a_dt);

		// 物理空間を1ステップ進める。必ず Physics フェーズの前に置くこと。
		//   ・上の BeginFrame(Start フェーズ)で作ったボディをここでまとめて空間へ入れるので、
		//     置いたそのフレームから判定クエリに乗る
		//   ・動くボディの位置合わせ(Update フェーズの SyncPhysicsBodySystem)の後なので、
		//     判定クエリ(Physics フェーズ)は今フレームの位置を見る
		{
			ENGINE_PROFILE_SCOPE("Physics_Update");
			a_world.RefResource<Physics::PhysicsWorld>().Update(a_dt);
		}

		a_world.RunSystem(ESystemPhase::Physics, a_dt);
		a_world.RunSystem(ESystemPhase::Animation, a_dt);
		a_world.RunSystem(ESystemPhase::Camera, a_dt);
		a_world.RunSystem(ESystemPhase::PostUpdate, a_dt);
	}

	void RunWorldDraw(Engine::ECS::World& a_world)
	{
		using Engine::ECS::ESystemPhase;

		// このワールドで出てきたアニメーションモデルの BLAS と頂点領域を用意する。
		// 描画のシステムは用意された領域の位置を読むので、必ず PreDraw より前
		if (auto* _pMainEngine = a_world.RefEngineServices()->pMainEngine)
		{
			if (auto* _pGE = _pMainEngine->RefGraphicsEngine())
			{
				_pGE->RefDrawSubmitter()->ProcessDynamicRaytracingInit(a_world);
			}
		}

		a_world.RunSystem(ESystemPhase::PreDraw, 0.0f);
		a_world.RunSystem(ESystemPhase::Draw, 0.0f);
		a_world.RunSystem(ESystemPhase::PostDraw, 0.0f);
	}

	void BaseScene::Enter(MainEngine& a_engine)
	{
		// 初期化中
		m_state = EState::PreLoad;

		//----------------------------------------------------------------------
		// 読み込みの場を作る
		//
		// ここから Exit までにこのシーンが読んだものは、このシーンの持ち物として数える。
		// ほかのシーンやロード画面が同じものを読めば、そちらの持ち物にもなる
		//----------------------------------------------------------------------
		m_pResourceManager = a_engine.RefResourceManager();
		if (m_pResourceManager) m_loadScope = m_pResourceManager->CreateLoadScope("Scene");
		Resource::ScopedLoadScope _loadScope(m_loadScope);

		// ワールド作成
		m_upWorld = CreateSceneWorld(a_engine);

		// ECS外オブジェクトの生成
		// 中身はシーン読み込み(Archive)またはエディターの AddObject で追加される。
		// 自シーンのワールドを渡し、各オブジェクトへは ObjectContext 経由で配らせる。
		m_upObjectManager = std::make_unique<GameObject::ObjectManager>(m_upWorld.get());

		// 音量の席を取る。値はシーンファイルを読んだときに流し込まれる
		m_audio.Register(a_engine.RefAudioManager());

		// 物理の設定(重力)の流し込み先。ここで既定値を入れ、シーンファイルを読んだときに上書きされる
		if (m_upWorld && m_upWorld->HasResource<Physics::PhysicsWorld>())
		{
			m_physics.Register(&m_upWorld->RefResource<Physics::PhysicsWorld>());
		}
	}

	//======================================================================================
	// 読み込み
	//--------------------------------------------------------------------------------------
	// 1フレームで組み立て切ると、重いシーン(Desert_02 で約1秒)の間は画面が止まり、
	// ロード画面のバーも動かない。そこで毎フレーム少しずつ進める。
	//
	// ・先読みは予算(PRELOAD_BUDGET_MS)の範囲で要求する。
	//   その場で読む種別(アニメーター・エフェクト・プレハブなど)が重いので、
	//   ここで区切ると読み込み中もフレームが回る。
	// ・先読みを済ませてから組み立てるので、組み立てと初期化のフェーズ(Fixup)は
	//   キャッシュに当たって軽くなる。
	// ・物理への登録は Start で行われるので、全エンティティが Start を通り終えるまで
	//   (= 動き出していない数が 0 になるまで)待ってから Ready にする。
	//   モデルの到着待ちで Awake に止まっているものもここで待つ。
	// ・待ちの打ち切りは「何も読み込んでいない時間」で決める。読み込み中のものがある間は待つ
	//   (地形のような重いモデルは1つで十数秒かかり、待ち始めからの時間で切ると届く前に始まってしまう)。
	//======================================================================================
	namespace
	{
		// 1フレームで先読みに使ってよい時間。少なくとも1件は進める
		constexpr double PRELOAD_BUDGET_MS = 8.0;

		// 進み具合のうち先読みが占める割合(先読み一覧が空なら全部を組み立て側に回す)
		constexpr float PRELOAD_PROGRESS_WEIGHT = 0.7f;

		// 落ち着き待ちの打ち切り : もう届かないものを待ち続けてシーンが始まらないのを防ぐ。
		// 読み込み中のアセットが1つも無いまま、動き出していないものが残ってこれだけ経ったら打ち切る
		constexpr double SETTLE_TIMEOUT_SEC = 10.0;

		// 読み込み中のものがあっても、待ち始めからこれだけ経ったら打ち切る(読み込みが詰まったときの保険)
		constexpr double SETTLE_HARD_TIMEOUT_SEC = 120.0;

		double ElapsedMs(std::chrono::steady_clock::time_point a_begin)
		{
			return std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - a_begin).count();
		}
	}

	void BaseScene::BeginLoad(const std::string& a_fileDir, const std::string& a_fileName, bool a_isPreLoad)
	{
		Resource::ScopedLoadScope _loadScope(m_loadScope);

		m_fileDir = a_fileDir;
		m_fileName = a_fileName;

		m_preLoadIndex = 0;
		m_preLoadDoneCount = 0;
		m_preLoadWaitVec.clear();

		m_settleMaxRemaining = 0;
		m_settleProgress = 0.0f;
		m_isSettleStarted = false;

		m_loadStartTime = std::chrono::steady_clock::now();

		// 先読みしないときは一覧を読み終えたことにする(進み具合も満たしておく)
		if (!a_isPreLoad)
		{
			m_preLoadIndex = m_config.GetPreLoadAssetGUIDs().size();
			m_preLoadDoneCount = m_preLoadIndex;
		}

		m_state = EState::PreLoad;
	}

	void BaseScene::UpdateLoad(Resource::ResourceManager& a_resourceManager)
	{
		if (m_state == EState::Ready) return;

		// 先読み・組み立て・落ち着き待ちで読むものは、このシーンの持ち物
		Resource::ScopedLoadScope _loadScope(m_loadScope);

		// 落ち着き待ちの間に動き出したもの(BGMの進行役など)が鳴らす音も、このシーンの音量で鳴らす
		Audio::VolumeScopeGuard _volumeScope(m_audio.RefAudioManager(), m_audio.GetVolumeScopeID());

		const auto _frameBegin = std::chrono::steady_clock::now();

		//------------------------------------------------------------------
		// 先読み : 予算の範囲で要求する
		//------------------------------------------------------------------
		if (m_state == EState::PreLoad)
		{
			Time::HangWatchdog::MarkPhase("BaseScene::UpdateLoad 先読み");
			if (!UpdatePreLoad(a_resourceManager, PRELOAD_BUDGET_MS)) return;
			m_state = EState::Build;

			// 予算を使い切っていたら組み立ては次のフレーム
			if (ElapsedMs(_frameBegin) >= PRELOAD_BUDGET_MS) return;
		}

		//------------------------------------------------------------------
		// 組み立て : シーンファイルを読む(1フレームで済ませる)
		//------------------------------------------------------------------
		if (m_state == EState::Build)
		{
			Time::HangWatchdog::MarkPhase("BaseScene::UpdateLoad 組み立て(シーンファイル)");
			BuildFromFile();
			m_state = EState::Settle;

			// 軽ければ同じフレームで落ち着き待ちまで進める(ポーズ画面などは1フレームで済む)
			if (ElapsedMs(_frameBegin) >= PRELOAD_BUDGET_MS) return;
		}

		//------------------------------------------------------------------
		// 落ち着き待ち : 全エンティティが Start を通り終えるまで
		//------------------------------------------------------------------
		if (m_state == EState::Settle)
		{
			Time::HangWatchdog::MarkPhase("BaseScene::UpdateLoad 落ち着き待ち");
			if (!UpdateSettle(a_resourceManager)) return;
			m_state = EState::Ready;

			ENGINE_LOG("[Scene] 読み込み完了 : %s (%.0f ms)", m_fileName.c_str(), ElapsedMs(m_loadStartTime));
		}
	}

	float BaseScene::GetLoadProgress() const
	{
		if (m_state == EState::Ready) return 1.0f;

		const size_t _total = m_config.GetPreLoadAssetGUIDs().size();
		const float _preLoadRatio = (_total == 0) ? 1.0f : static_cast<float>(m_preLoadDoneCount) / static_cast<float>(_total);
		const float _preLoadWeight = (_total == 0) ? 0.0f : PRELOAD_PROGRESS_WEIGHT;

		return std::clamp(_preLoadWeight * _preLoadRatio + (1.0f - _preLoadWeight) * m_settleProgress, 0.0f, 1.0f);
	}

	//======================================================================================
	// 先読み
	//--------------------------------------------------------------------------------------
	// 参照は持たない。読んだものはキャッシュに残り、組み立てやシステムが
	// 同じGUIDを引いたときにそれを受け取る。
	// キャッシュを片付けるのはシーンが1つも残らなくなったときだけなので、
	// このシーンを開いている間に誰も持っていなくても捨てられない。
	//
	// ジョブへ流す種別(モデル・テクスチャなど)は要求しただけで次へ進み、
	// 届いたかは UpdatePreLoadWait で数える。届くのは組み立てと並んでいてよい
	//======================================================================================
	bool BaseScene::UpdatePreLoad(Resource::ResourceManager& a_resourceManager, double a_budgetMs)
	{
		const auto& _guidVec = m_config.GetPreLoadAssetGUIDs();
		const auto _begin = std::chrono::steady_clock::now();

		while (m_preLoadIndex < _guidVec.size())
		{
			const Core::GUID& _guid = _guidVec[m_preLoadIndex++];

			// 読めない種別・消えたアセットは読み飛ばす(止まらないように済んだ扱い)
			if (!a_resourceManager.RequestLoadByGUID(_guid) ||
				a_resourceManager.GetStateByGUID(_guid) != Resource::EResourceState::Loading)
			{
				// その場で読み切れたもの(前のシーンから残っていたものも含む)
				WarmUpParticlePools(a_resourceManager, _guid);
				++m_preLoadDoneCount;
			}
			else
			{
				m_preLoadWaitVec.push_back(_guid);
			}

			if (ElapsedMs(_begin) >= a_budgetMs) break;
		}

		UpdatePreLoadWait(a_resourceManager);

		return m_preLoadIndex >= _guidVec.size();
	}

	void BaseScene::UpdatePreLoadWait(Resource::ResourceManager& a_resourceManager)
	{
		std::erase_if(m_preLoadWaitVec,
			[this, &a_resourceManager](const Core::GUID& a_guid)
			{
				if (a_resourceManager.GetStateByGUID(a_guid) == Resource::EResourceState::Loading) return false;

				// ジョブで読み終わったもの
				WarmUpParticlePools(a_resourceManager, a_guid);
				++m_preLoadDoneCount;
				return true;
			});
	}

	//======================================================================================
	// 組み立て
	//--------------------------------------------------------------------------------------
	// 形式は起動設定任せ(Auto)。JSON を読む設定なら .ojscene 優先、読まない設定(提出用)は .obscene のみ。
	// 場所が無いシーン(保存前に作ったものなど)は空のまま進める
	//======================================================================================
	void BaseScene::BuildFromFile()
	{
		if (m_fileName.empty()) return;

		Persistence::Archive _ar(Persistence::Archive::EMode::Load, m_fileDir, m_fileName, "scene");
		Archive(_ar);
	}

	//======================================================================================
	// 落ち着き待ち
	//--------------------------------------------------------------------------------------
	// 回すのは初期化のフェーズ(BeginFrame)と物理への反映だけ。
	// 入力・更新・描画のフェーズと GameObject は回さない
	// (シーンの進行役の経過時間やBGMが、読み込み中に始まらないように)。
	//======================================================================================
	bool BaseScene::UpdateSettle(Resource::ResourceManager& a_resourceManager)
	{
		if (!m_isSettleStarted)
		{
			m_isSettleStarted = true;
			m_settleStartTime = std::chrono::steady_clock::now();
			m_settleBusyTime = m_settleStartTime;
		}

		// 初期化のフェーズを通す。リソースが届いていないものは Awake に残る
		m_upWorld->BeginFrame();

		// Start で作ったボディを空間へ入れておく(物理を進めはしない)
		m_upWorld->RefResource<Physics::PhysicsWorld>().FlushPendingBodies();

		// 先読みのうちジョブへ流したもの
		UpdatePreLoadWait(a_resourceManager);

		//------------------------------------------------------------------
		// 進み具合
		//
		// 動き出していないエンティティの数だけで測ると、重いモデルを待つ数体だけが残った間
		// ほぼ 100% のまま止まって見える。読み込み中のアセットの数も残りに足し、
		// これまでで一番多かった残りに対する割合で進める(戻らないよう最大値を取る)
		//------------------------------------------------------------------
		const uint32_t _pending = m_upWorld->GetPendingStartCount();
		const uint32_t _remaining = _pending + a_resourceManager.GetInFlightLoadCount()
			+ static_cast<uint32_t>(m_preLoadWaitVec.size());
		m_settleMaxRemaining = std::max(m_settleMaxRemaining, _remaining);
		if (m_settleMaxRemaining > 0)
		{
			const float _ratio = 1.0f - static_cast<float>(_remaining) / static_cast<float>(m_settleMaxRemaining);
			m_settleProgress = std::max(m_settleProgress, std::clamp(_ratio, 0.0f, 1.0f));
		}

		if (_pending == 0 && m_preLoadWaitVec.empty())
		{
			m_settleProgress = 1.0f;
			return true;
		}

		// 読み込み中のものがあるうちは待つ(重いモデルが届く前に始めない)
		const bool _isBusy = (a_resourceManager.GetInFlightLoadCount() > 0) || !m_preLoadWaitVec.empty();
		if (_isBusy)
		{
			m_settleBusyTime = std::chrono::steady_clock::now();
		}

		// 届かないものを待ち続けない : 何も読み込んでいないのに動き出さないまま経ったら、知らせて先へ進める
		if (ElapsedMs(m_settleBusyTime) >= SETTLE_TIMEOUT_SEC * 1000.0 ||
			ElapsedMs(m_settleStartTime) >= SETTLE_HARD_TIMEOUT_SEC * 1000.0)
		{
			ENGINE_WARNING("[Scene] 読み込みの待ちを打ち切りました : %s (動き出していないエンティティ %u / 未着の先読み %zu)",
				m_fileName.c_str(), _pending, m_preLoadWaitVec.size());
			return true;
		}

		return false;
	}

	//======================================================================================
	// 解放
	//--------------------------------------------------------------------------------------
	// エンティティを消すところまで。コンポーネントが借りているリソースは
	// 解放フック(ComponentTraits<T>::Release)が返すので、ここで数え直すことはしない。
	//
	// 当たり判定の空間はワールドの持ち物なので、ワールドと一緒に消える。
	// 残るのは「誰も持っていないリソースの破棄」だけで、これは他にシーンが
	// 残っているかを見ないと決められないので呼び出し側(SceneManager::PopScene)が持つ。
	//======================================================================================
	void BaseScene::Exit()
	{
		// ECS の計測の結果を書く : ワールドを片付けると取れなくなるので先に
		const MainEngine* _pMainEngine = m_upWorld->RefEngineServices()->pMainEngine;
		ECS::ECSWorldProfiler* _pProfiler = m_upWorld->RefProfiler();
		if (_pMainEngine && _pProfiler && _pMainEngine->GetBuildConfig().isECSProfileLog)
		{
			_pProfiler->WriteReport(m_fileName);
		}

		{
			Resource::ScopedLoadScope _loadScope(m_loadScope);
			Time::HangWatchdog::MarkPhase("BaseScene::Exit ワールドの Release");
			m_upWorld->Release();
		}

		// 音量の席を返す。音を借りていたものは上の Release で返し終わっている
		m_audio.Unregister();

		// 物理空間はワールドの持ち物なので、ワールドより先に手を離す
		m_physics.Unregister();

		// 読み込みの場を外す : このシーンだけが読んだものは、次の片付けで捨てられる
		if (m_pResourceManager) m_pResourceManager->ReleaseLoadScope(m_loadScope);
		m_loadScope = Resource::PERSISTENT_LOAD_SCOPE;
	}

	void BaseScene::Update(float a_dt)
	{
		// 読み込み中は UpdateLoad だけが回す
		if (!IsReady()) return;

		// ECS の計測は読み込みが済んでから始める(読み込みの生成や引っ越しを数えない)
		if (const MainEngine* _pMainEngine = m_upWorld->RefEngineServices()->pMainEngine;
			_pMainEngine && _pMainEngine->GetBuildConfig().isECSProfileLog)
		{
			m_upWorld->EnableProfiler();
		}

		// ここで読んだもの(出したプレハブ・エフェクトなど)は、このシーンの持ち物
		Resource::ScopedLoadScope _loadScope(m_loadScope);

		// ここで発行された音には、このシーンの音量の札が付く
		Audio::VolumeScopeGuard _volumeScope(m_audio.RefAudioManager(), m_audio.GetVolumeScopeID());

		// 消えるもの(と子孫)を外し、初期化の残りを通してから回す
		m_upObjectManager->BeginFrame(a_dt);
		m_upObjectManager->PreUpdate(a_dt);

		RunWorldUpdate(*m_upWorld, a_dt);

		m_upObjectManager->Update(a_dt);
		m_upObjectManager->PostUpdate(a_dt);
	}

	void BaseScene::Draw()
	{
		// 組み立て途中のワールドは描かない
		if (!IsReady()) return;

		// 描くときに読むもの(飾りのテクスチャ・フォントなど)も、このシーンの持ち物
		Resource::ScopedLoadScope _loadScope(m_loadScope);

		// 描画のフェーズで鳴らすもの(エフェクトの再生など)もこのシーンの音量で鳴らす
		Audio::VolumeScopeGuard _volumeScope(m_audio.RefAudioManager(), m_audio.GetVolumeScopeID());

		// 判定メッシュのボディのAABBをデバッグ表示へ積む(静的=水色、動く=黄色)。
		// 積む先はエンジン側の置き場で、実際に出すかどうかは
		// DebugDrawOption(エディターの表示設定)が決める
		m_upWorld->RefResource<Engine::Physics::PhysicsWorld>()
			.DrawDebug(m_upWorld->RefEngineServices()->pDebugDraw);

		RunWorldDraw(*m_upWorld);

		m_upObjectManager->PreDraw(0.0f);
		m_upObjectManager->Draw(0.0f);
		m_upObjectManager->PostDraw(0.0f);
	}

	void BaseScene::Archive(Persistence::Archive& a_ar)
	{
		// 読み込み(エディターでの開き直しなど)で読むものも、このシーンの持ち物
		Resource::ScopedLoadScope _loadScope(m_loadScope);

		// セーブ時のみ : 保存対象のエンティティを事前収集
		std::vector<ECS::Entity> _entityVec = {};
		if (a_ar.GetMode() == Persistence::Archive::EMode::Save) _entityVec = CollectSavedEntities();
		size_t _entityCount = _entityVec.size();

		// ---------------------------------------------------------
		// 配列の処理（セーブ時はサイズを書き込み、ロード時は読み込んで_entityCountに入る）
		// ---------------------------------------------------------
		if (a_ar.BeginArray("Entities", _entityCount))
		{
			for (size_t _i = 0; _i < _entityCount; ++_i)
			{
				if (a_ar.BeginObject(_i))
				{
					ArchiveEntity(a_ar, (_i < _entityVec.size()) ? _entityVec[_i] : ECS::Entity{});
					a_ar.EndObject(); // エンティティオブジェクトの終了
				}
			}
			a_ar.EndArray(); // エンティティ配列の終了
		}

		// ---------------------------------------------------------
		// ECS外オブジェクト(GameObject)のシリアライズ
		// タイプインデックス / GUID / データ を ObjectManager 側で処理する。
		// ---------------------------------------------------------
		if (m_upObjectManager)
		{
			m_upObjectManager->Archive(a_ar);
		}

		ArchiveSceneSettings(a_ar);
	}

	//======================================================================================
	// セーブ時のみ：保存対象のエンティティを事前収集
	//
	// 実行中にプレハブから出したもの(TransientTag)は飛ばす。
	// 書き込むと、次に開いたときにスポナーが出し直すぶんと二重になる
	//======================================================================================
	std::vector<ECS::Entity> BaseScene::CollectSavedEntities()
	{
		std::vector<ECS::Entity> _entityVec = {};
		const ECS::ComponentTypeID _transientTypeID = m_upWorld->GetCompTypeID<Engine::ECS::TransientTag>();

		m_upWorld->ForEach<Engine::ECS::GUIDComponent>(
			[this, &_entityVec, _transientTypeID](ECS::Chunk* a_pChunk, uint32_t a_count, Engine::ECS::GUIDComponent* /*a_guidArray*/)
			{
				for (size_t _i = 0; _i < a_count; ++_i)
				{
					const ECS::Entity _entity = a_pChunk->entityData[_i];
					if (m_upWorld->HasComponent(_entity, _transientTypeID)) continue;

					_entityVec.push_back(_entity);
				}
			}
		);

		return _entityVec;
	}

	// エンティティ1つ : コンポーネント名の一覧と、各コンポーネントの中身。
	// ロード時は名前の一覧からエンティティを作る(a_saveEntity はセーブ時だけ使う)
	void BaseScene::ArchiveEntity(Persistence::Archive& a_ar, ECS::Entity a_saveEntity)
	{
		std::vector<std::string> _compNames;
		ECS::Entity _entity;

		// 【セーブ時のみ】エンティティからコンポーネント名リストを作成
		if (a_ar.GetMode() == Persistence::Archive::EMode::Save)
		{
			_entity = a_saveEntity;
			_compNames = m_upWorld->GetComponentNames(m_upWorld->GetSignature(_entity));
		}

		// コンポーネント名のリストを保存 or 読み込み
		// セーブなら書き込まれ、ロードなら _compNames にデータが入る
		a_ar.VectorField("ComponentNames", _compNames);

		// 【ロード時のみ】読み込んだリストからシグネチャを作り、エンティティを生成
		if (a_ar.GetMode() == Persistence::Archive::EMode::Load)
		{
			ECS::Signature _sig = {};
			for (const std::string& _name : _compNames)
			{
				ECS::ComponentTypeID _typeID = m_upWorld->GetCompTypeID(_name);
				if (_typeID != ECS::Limits::INVALID_COMPONENTTYPEID)
				{
					_sig.set(_typeID);
				}
			}
			_entity = m_upWorld->CreateEntity(_sig);
		}

		// ---------------------------------------------------------
		// 各コンポーネントデータのシリアライズ
		// ---------------------------------------------------------
		for (const std::string& _name : _compNames)
		{
			ECS::ComponentTypeID _typeID = m_upWorld->GetCompTypeID(_name);
			if (_typeID == ECS::Limits::INVALID_COMPONENTTYPEID) continue;

			auto _func = m_upWorld->GetCompFunc(_typeID).archive;
			if (_func)
			{
				// セーブもロードも同じグループ構造で実行
				if (a_ar.BeginGroup(_name))
				{
					void* _data = m_upWorld->NRefData(_entity, _typeID);
					_func(a_ar, _data);
					a_ar.EndGroup();
				}
			}
		}
	}

	// シーンの環境設定・音量・物理・ワールドのリソース
	void BaseScene::ArchiveSceneSettings(Persistence::Archive& a_ar)
	{
		// ---------------------------------------------------------
		// シーンの環境設定
		// 読み込み後はテクスチャ(空・フォグのノイズ)の読み込みを始めさせる
		// (実体が届くのは待たない)
		// ---------------------------------------------------------
		if (a_ar.BeginGroup("Ambient"))
		{
			m_ambient.Archive(a_ar);
			a_ar.EndGroup();
		}

		// ---------------------------------------------------------
		// シーンの音量(区切りで囲む。無ければ既定値の素通しのまま)
		// ---------------------------------------------------------
		if (a_ar.BeginGroup("Audio"))
		{
			Persistence::ArchiveSection _section(a_ar, "SceneAudio");
			m_audio.Archive(a_ar);
			a_ar.EndGroup();
		}

		// ---------------------------------------------------------
		// シーンの物理の設定(重力。区切りで囲む)
		// ---------------------------------------------------------
		if (a_ar.BeginGroup("Physics"))
		{
			Persistence::ArchiveSection _section(a_ar, "ScenePhysics");
			m_physics.Archive(a_ar);
			a_ar.EndGroup();
		}

		// ---------------------------------------------------------
		// ワールドのリソース(登録されたものだけ。区切りで囲む)
		// ---------------------------------------------------------
		if (a_ar.BeginGroup("Resources"))
		{
			Persistence::ArchiveSection _section(a_ar, "SceneResources");
			ArchiveWorldResources(a_ar);
			a_ar.EndGroup();
		}

		if (a_ar.IsLoading())
		{
			if (auto* _pServices = m_upWorld->RefEngineServices(); _pServices && _pServices->pResourceManager)
			{
				m_ambient.RequestLoadAssets(*_pServices->pResourceManager);
			}
		}
	}

	//======================================================================================
	// ワールドのリソースの読み書き
	//--------------------------------------------------------------------------------------
	// エンティティの ComponentNames と同じく名前で引く。1件ずつ区切りで囲むので、
	// 今は登録されていないリソースがファイルにあっても読み飛ばせる
	//======================================================================================
	void BaseScene::ArchiveWorldResources(Persistence::Archive& a_ar)
	{
		const ECS::ResourceMetaRegistry& _registry = m_upWorld->GetResourceRegistry();

		// セーブ時のみ : 保存できるものを集める
		std::vector<const ECS::ResourceMeta*> _saveVec = {};
		if (a_ar.GetMode() == Persistence::Archive::EMode::Save)
		{
			for (const ECS::ResourceMeta& _meta : _registry.GetAll())
			{
				if (_meta.func.archive && m_upWorld->NRefResource(_meta.typeID)) _saveVec.push_back(&_meta);
			}
		}

		size_t _count = _saveVec.size();
		if (!a_ar.BeginArray("Entries", _count)) return;

		for (size_t _i = 0; _i < _count; ++_i)
		{
			if (!a_ar.BeginObject(_i)) continue;

			{
				std::string _name = (a_ar.GetMode() == Persistence::Archive::EMode::Save) ? _saveVec[_i]->name : std::string{};
				a_ar.Field("Name", _name);

				Persistence::ArchiveSection _entry(a_ar, "SceneResource");

				const ECS::ResourceMeta* _pMeta = _registry.Find(_name);
				void* _pData = _pMeta ? m_upWorld->NRefResource(_pMeta->typeID) : nullptr;
				if (_pData && _pMeta->func.archive) _pMeta->func.archive(a_ar, _pData);
			}

			a_ar.EndObject();
		}

		a_ar.EndArray();
	}
}