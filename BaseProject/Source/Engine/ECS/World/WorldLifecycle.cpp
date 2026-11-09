#include "World.h"

#include "Engine/EditorField/EditorField.h"
#include "Engine/ECS/Component/GUIDComponent.h"
#include "Engine/ECS/Component/HierarchyComponent.h"
#include "Engine/ECS/Resource/HierarchyResource.h"
#include "Engine/ECS/Resource/ResourceWaitResource.h"

namespace Engine::ECS
{
	//======================================================================================
	// エンジンが前提にしているコンポーネントの登録
	//--------------------------------------------------------------------------------------
	// 名前は保存データのキーなので変えない。登録済みなら何も起きない
	//======================================================================================
	void World::RegisterEngineComponents()
	{
		m_pComponentRegistry->RegisterType<PostDeserializeTag>("PostDeserializeTag");
		m_pComponentRegistry->RegisterType<AwakeTag>("AwakeTag");
		m_pComponentRegistry->RegisterType<StartTag>("StartTag");
		m_pComponentRegistry->RegisterType<ActiveTag>("ActiveTag");
		m_pComponentRegistry->RegisterType<ReleaseTag>("ReleaseTag");
		m_pComponentRegistry->RegisterType<GUIDComponent>("GUIDComponent");
		m_pComponentRegistry->RegisterType<HierarchyComponent>("HierarchyComponent");
	}

	//======================================================================================
	// フレームの先頭処理
	//--------------------------------------------------------------------------------------
	// PostDeserialize -> Awake -> Start -> Active をこの1回で通しきる。
	// 各フェーズの遷移ごとに引っ越しを流し込むのがその要。
	//
	// AdvanceLifecycle はタグの張り替えを「予約」するだけなので、流さないと反映が
	// 次の BeginFrame になる。つまりフェーズが1段進むのに1フレームかかり、
	// 生成命令を出してから描画されるまで4フレーム待たされていた
	// (弾やエフェクトが遅れて見える原因)。
	//
	// システムが実行中に足したコンポーネントも、遷移の前に流しておくこと。
	// AdvanceLifecycle は張り替え先をその場のシグネチャから作るので、予約が
	// 残っていると後から流したほうに上書きされて消える。
	//======================================================================================
	void World::BeginFrame()
	{
		// 階層の変更通知をリセット
		RefResource<HierarchyResource>().isDirty = false;

		// システムのソート
		m_systemManager.Sort();

		// エンティティの一括作成
		ApplyReservedCreate();

		// エンティティの引っ越し
		ApplyReservedChange();

		// 解放されるものの子孫にもタグを広げる。
		// 引っ越しが済んだ後に呼ぶので、この時点で親にはもうタグが付いている。
		// ここで広げておけば、親子ともに同じフレームの Release フェーズを通ってから消える
		PropagateReleaseToChildren();

		// 削除前にリリース処理を走らせる
		RunSystem(ESystemPhase::Release, 0.0f);
		CollectReleasedEntities();

		// エンティティの一括削除
		ApplyReservedRemove();

		// エンティティ削除後にエンティティをリフレッシュ
		// 作り直しに回されたものは PostDeserializeTag が予約されるだけなので、
		// ここで流しておかないと下の初期化フェーズに乗り遅れて1フレーム待たされる
		ApplyReservedRefresh();
		ApplyReservedChange();

		// ---------------------------------------------------------
		// 初期化システムズ
		// ---------------------------------------------------------

		// GUID の索引が古くなるのは、新しい GUID が現れたときだけ。
		// 新しいエンティティは必ず PostDeserialize を通るので、そこを見る
		// (弾の引っ越しや削除では作り直さない。消えたものは引くときに弾かれる)。
		// 走る前は GUID を引くシステムのため、走った後は GUID を付けたものを拾うために立てる
		bool _hasNewEntity = false;
		ForEach<PostDeserializeTag>(
			[&_hasNewEntity](Chunk* /*a_pChunk*/, uint32_t /*a_count*/, PostDeserializeTag* /*a_pTag*/)
			{
				_hasNewEntity = true;
			}
		);
		m_isGuidIndexDirty = m_isGuidIndexDirty || _hasNewEntity;

		RunSystem(ESystemPhase::PostDeserialize, 0.0f);
		ApplyReservedChange();
		AdvanceLifecycle<PostDeserializeTag, AwakeTag>();
		ApplyReservedChange();

		m_isGuidIndexDirty = m_isGuidIndexDirty || _hasNewEntity;

		RunSystem(ESystemPhase::Awake, 0.0f);
		ApplyReservedChange();

		// リソースが揃ったエンティティだけ Start へ進める。
		// 揃っていないものは AwakeTag のまま残り、次のフレームで再判定される。
		//
		// Start の中で個別にスキップしないのは、同じエンティティに
		// Start 系が複数ぶら下がっていて「一部だけ走った」状態を作れないため。
		// 領域確保をするシステムがあるので、二重実行はそのままリークになる
		{
			auto& _waitRes = RefResource<ResourceWaitResource>();

			AdvanceLifecycle<AwakeTag, StartTag>(
				[&_waitRes](Entity a_entity)
				{
					return !_waitRes.IsWaiting(a_entity);
				}
			);

			ApplyReservedChange();

			// 判定はフレームごとにやり直す
			_waitRes.waitingEntities.clear();
		}

		RunSystem(ESystemPhase::Start, 0.0f);
		ApplyReservedChange();
		AdvanceLifecycle<StartTag, ActiveTag>();
		ApplyReservedChange();
	}

	//======================================================================================
	// ワールドの解放
	//--------------------------------------------------------------------------------------
	// エンティティを全部消す。コンポーネントが借りているリソースは、
	// 消すときに解放フック(ComponentTraits<T>::Release)が必ず返すので、
	// ここでリソースを数え直す必要はない。
	//
	// 参照が 0 になった実体を捨てるのはシーンの切れ目
	// (SceneManager::PopScene から ResourceManager::SweepUnusedAll)。
	//======================================================================================
	void World::Release()
	{
		// 動いているものを後始末へ回す
		AdvanceLifecycle<ActiveTag, ReleaseTag>();
		ApplyReservedChange();

		// 削除前にリリース処理を走らせる
		RunSystem(ESystemPhase::Release, 0.0f);
		CollectReleasedEntities();

		// エンティティの一括削除
		ApplyReservedRemove();

		// 後始末を通さずに残っているもの(Release フェーズへ乗らなかったもの)を片付ける
		ApplyReservedChange();
		for (const auto& _loca : m_storage.GetAllEntityLocation())
		{
			if (!_loca.pChunk) continue;
			ReserveRemoveEntity(_loca.pChunk->entityData[_loca.chunkIndex]);
		}
		ApplyReservedRemove();

		ENGINE_LOG("Worldの解放");
	}

	//======================================================================================
	// まだ動き出していないエンティティの数
	//--------------------------------------------------------------------------------------
	// 初期化のフェーズはタグで表しているので、途中のタグを持つものを数える。
	//   PostDeserializeTag : 読み込んだ直後(参照の解決前)
	//   AwakeTag           : リソースの到着待ち(ModelReadyGateSystem などが止めている)
	//   StartTag           : Start の直前
	// 0 になれば、読み込んだエンティティは全部 Start(物理への登録など)を通り終えている
	//======================================================================================
	uint32_t World::GetPendingStartCount()
	{
		uint32_t _count = 0;
		auto _countChunk = [&_count](Chunk* /*a_pChunk*/, uint32_t a_count, auto* /*a_pTag*/)
			{
				_count += a_count;
			};

		ForEach<PostDeserializeTag>(_countChunk);
		ForEach<AwakeTag>(_countChunk);
		ForEach<StartTag>(_countChunk);

		return _count;
	}

	//======================================================================================
	// エンティティの解放予約
	//======================================================================================
	void World::ReserveReleaseEntity(const Entity& a_entity)
	{
		if (a_entity == Limits::INVALID_ENTITY) return;

		Signature _sig = GetSignature(a_entity);

		// すでに解放待ちなら積み直さない(寿命と撃破が同じフレームに重なる等)
		if (_sig.test(GetCompTypeID<ReleaseTag>())) return;

		// もう動かす必要はないので Active から外して Release へ移す。
		// BeginFrame では「引っ越し → Release実行 → ReleaseTag付きを削除」の順に流れるので、
		// 次のフレームの頭で解放処理まで済ませて消える
		if (_sig.test(GetCompTypeID<ActiveTag>()))
		{
			_sig.reset(GetCompTypeID<ActiveTag>());
		}
		_sig.set(GetCompTypeID<ReleaseTag>());

		ChangeEntityCmd _cmd = {};
		_cmd.entity = a_entity;
		_cmd.toSig = _sig;

		ReserveChangeSignature(_cmd);
	}

	//======================================================================================
	// GUIDからエンティティを探す
	//======================================================================================
	Entity World::GetEntity(const Core::GUID& a_guid)
	{
		// 未設定の GUID は誰も指していないものとして扱う(呼ぶ側も未設定なら引かない)
		if (a_guid == Core::DEFAULT_GUID) return Limits::INVALID_ENTITY;

		if (m_isGuidIndexDirty)
		{
			RebuildGuidIndex();
		}

		auto _it = m_guidIndexMap.find(a_guid);
		if (_it != m_guidIndexMap.end() && IsGuidIndexEntryValid(_it->second, a_guid))
		{
			return _it->second;
		}

		// 索引に無い・古い : 構造変更を通らずに GUID が書き換わった場合に備えて全件で探し直す。
		// (無いものを探すたびに全件になるのは以前と同じ)
		const Entity _found = FindEntityByScan(a_guid);
		if (_found != Limits::INVALID_ENTITY)
		{
			m_guidIndexMap[a_guid] = _found;
		}
		else if (_it != m_guidIndexMap.end())
		{
			m_guidIndexMap.erase(_it);
		}
		return _found;
	}

	void World::RebuildGuidIndex()
	{
		m_guidIndexMap.clear();

		ForEach<const GUIDComponent>(
			[this](Chunk* a_pChunk, uint32_t a_count, const GUIDComponent* a_guidArray)
			{
				for (uint32_t _i = 0; _i < a_count; ++_i)
				{
					const Core::GUID& _guid = a_guidArray[_i].guid;
					if (_guid == Core::DEFAULT_GUID) continue;

					// 同じ GUID が重なっていたら先に見つかったほう(以前の全件検索と同じ)
					m_guidIndexMap.emplace(_guid, a_pChunk->entityData[_i]);
				}
			}
		);

		m_isGuidIndexDirty = false;
	}

	Entity World::FindEntityByScan(const Core::GUID& a_guid)
	{
		Entity _res = Limits::INVALID_ENTITY;

		ForEach<const GUIDComponent>(
			[&a_guid, &_res](Chunk* a_pChunk, uint32_t a_count, const GUIDComponent* a_guidArray)
			{
				if (_res != Limits::INVALID_ENTITY) return;

				for (uint32_t _i = 0; _i < a_count; ++_i)
				{
					if (a_guidArray[_i].guid != a_guid) continue;

					_res = a_pChunk->entityData[_i];
					return;
				}
			}
		);

		return _res;
	}

	bool World::IsGuidIndexEntryValid(const Entity& a_entity, const Core::GUID& a_guid)
	{
		if (!IsAliveEntity(a_entity)) return false;
		if (!HasComponent<GUIDComponent>(a_entity)) return false;

		const GUIDComponent* _pGuid = RefData<GUIDComponent>(a_entity);
		return _pGuid && _pGuid->guid == a_guid;
	}

	void World::OnEntityStructureChanged()
	{
		// エンティティの構成が変わったので階層の作り直しを促す
		RefResource<HierarchyResource>().isDirty = true;
	}

	//======================================================================================
	// リフレッシュ(作り直し)の消化
	//--------------------------------------------------------------------------------------
	// 後始末を通してから初期化フェーズへ戻す。
	// モデルの差し替えなど、借りているものを取り直す必要がある編集で使う。
	//======================================================================================
	void World::ApplyReservedRefresh()
	{
		// 予約が無ければ Release フェーズを回し直す必要もない
		const std::vector<Entity> _refreshVec = m_commandBuffer.TakeRefresh();
		if (_refreshVec.empty()) return;

		// 頻繁に呼ばれることはない想定なので、溜まったぶんをそのまま回す
		for (const Entity& _entity : _refreshVec)
		{
			Signature _sig = GetSignature(_entity);
			if (_sig.test(GetCompTypeID<ActiveTag>()))
			{
				_sig.reset(GetCompTypeID<ActiveTag>());
			}
			_sig.set(GetCompTypeID<ReleaseTag>());

			ChangeEntityCmd _cmd = {};
			_cmd.entity = _entity;
			_cmd.toSig = _sig;
			ChangeSignature(_cmd);
		}

		// リリース処理
		RunSystem(ESystemPhase::Release, 0.0f);

		// リリースされたものを初期化処理に回す
		AdvanceLifecycle<ReleaseTag, PostDeserializeTag>();
	}

	//======================================================================================
	// ReleaseTag が付いているものを削除予定へ積む
	//======================================================================================
	void World::CollectReleasedEntities()
	{
		ForEach<ReleaseTag>(
			[this]
			(
				Chunk* a_pChunk,
				uint32_t a_count,
				ReleaseTag* a_releaseTag
				)
			{
				(void)a_releaseTag;
				for (uint32_t _i = 0; _i < a_count; ++_i)
				{
					ReserveRemoveEntity(a_pChunk->entityData[_i]);
				}
			}
		);
	}

	//======================================================================================
	// 解放されるエンティティの子孫にも ReleaseTag を広げる
	//--------------------------------------------------------------------------------------
	// HierarchyComponent が持っているのは親だけなので、子は「親が誰か」を見て探す。
	// 親→子の対応表はどこにも無く、作っても親子が変わるたびに作り直しになるため、
	// 解放が起きたフレームだけ層ごとに舐める。
	//
	//   1周目 : 親が解放される子
	//   2周目 : その子が親になっている孫
	//   ...
	// 新しく見つからなくなったら終わり。すでに対象に入っているものは飛ばすので、
	// 親子が循環していても止まる。
	//
	// タグを付けるのは全部見終わってから。反復の最中に引っ越しをかけると
	// チャンクの中身が動いて、走査そのものが壊れる。
	//======================================================================================
	void World::PropagateReleaseToChildren()
	{
		const ComponentTypeID _releaseTypeID = GetCompTypeID<ReleaseTag>();
		const ComponentTypeID _activeTypeID  = GetCompTypeID<ActiveTag>();
		if (_releaseTypeID == Limits::INVALID_COMPONENTTYPEID) return;

		//----------------------------------------------------------------------
		// このフレームに解放されるもの
		//----------------------------------------------------------------------
		std::unordered_set<Entity> _releasing = {};

		ForEach<ReleaseTag>(
			[&_releasing]
			(
				Chunk* a_pChunk,
				uint32_t a_count,
				ReleaseTag* a_releaseTag
				)
			{
				(void)a_releaseTag;
				for (uint32_t _i = 0; _i < a_count; ++_i)
				{
					_releasing.insert(a_pChunk->entityData[_i]);
				}
			}
		);

		if (_releasing.empty()) return;

		//----------------------------------------------------------------------
		// 子・孫…と辿って集める
		//----------------------------------------------------------------------
		// 深さの保険。親子が循環していなくてもここで必ず止まる
		constexpr int MAX_DEPTH = 32;

		std::vector<Entity> _found = {};
		std::vector<Entity> _targets = {};

		for (int _depth = 0; _depth < MAX_DEPTH; ++_depth)
		{
			_found.clear();

			ForEach<const HierarchyComponent>(
				[&_releasing, &_found]
				(
					Chunk* a_pChunk,
					uint32_t a_count,
					const HierarchyComponent* a_hierarchyArray
					)
				{
					for (uint32_t _i = 0; _i < a_count; ++_i)
					{
						const Entity _parent = a_hierarchyArray[_i].parentID;
						if (_parent == Limits::INVALID_ENTITY) continue;

						// 親が解放されないなら、この子はそのまま残す
						if (!_releasing.contains(_parent)) continue;

						// すでに対象になっているものは数えない(循環よけも兼ねる)
						const Entity _child = a_pChunk->entityData[_i];
						if (_releasing.contains(_child)) continue;

						_found.push_back(_child);
					}
				}
			);

			// これ以上ぶら下がっていない
			if (_found.empty()) break;

			for (const Entity& _child : _found)
			{
				_releasing.insert(_child);
				_targets.push_back(_child);
			}
		}

		if (_targets.empty()) return;

		//----------------------------------------------------------------------
		// タグを付ける(走査が終わってから)
		//----------------------------------------------------------------------
		for (const Entity& _child : _targets)
		{
			Signature _sig = GetSignature(_child);

			// もう動かす必要はないので Active から外して Release へ移す。
			// この後すぐ Release フェーズが走るので、借りているものは返ってから消える
			if (_activeTypeID != Limits::INVALID_COMPONENTTYPEID)
			{
				_sig.reset(_activeTypeID);
			}
			_sig.set(_releaseTypeID);

			ChangeEntityCmd _cmd = {};
			_cmd.entity = _child;
			_cmd.toSig = _sig;

			ChangeSignature(_cmd);
		}

		// 階層が変わったので通知しておく
		OnEntityStructureChanged();
	}
}
