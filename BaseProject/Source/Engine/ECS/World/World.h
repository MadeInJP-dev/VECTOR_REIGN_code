#pragma once

#include "Engine/ECS/World/EntityManager/EntityManager.h"
#include "CommandBuffer.h"
#include "Engine/ECS/World/EntityManager/ArchetypeStorage/Chunk.h"
#include "Engine/ECS/World/EntityManager/ArchetypeStorage/Archetype.h"
#include "Engine/ECS/ComponentRegistry/ComponentMetaRegistry.h"
#include "Engine/ECS/Schedule/SystemSchedule.h"
#include "SystemRunner.h"
#include "Engine/ECS/Schedule/SystemPhase.h"
#include "Engine/ECS/Schedule/TaskAccess.h"
#include "Engine/ECS/World/ResourceStore/ResourceStore.h"
#include "Engine/ECS/World/ResourceStore/ResourceMetaRegistry.h"
#include "Engine/ECS/Components/Lifecycle/LifecycleTag.h"

namespace Engine::ECS
{
	class ECSWorldProfiler;
	class ECSEngine;

	// クエリから除外するコンポーネント
	template<typename... Excludes> struct Exclude {};

	// クエリの絞り込みにだけ使うコンポーネント(配列としては渡さない)
	template<typename... Includes> struct Include {};

	// カスタムタスクの依存(読み込み / 書き込み)
	template<typename... Comps> struct ReadList {};
	template<typename... Comps> struct WriteList {};

	//==========================================================================================
	// ワールド
	//
	// ECS の窓口。エンティティ・コンポーネント・システム・リソースへの操作はすべてここを通す。
	// 実処理は各部品(EntityManager / CommandBuffer / SystemSchedule / ResourceStore)が持ち、
	// ワールドは「いつ・どの順で動かすか」を決める。
	//
	// 構造の変更(生成・削除・コンポーネントの付け外し)は反復中にできないので、
	// Reserve* で予約し、BeginFrame(または ApplyReservedChange)でまとめて反映する。
	//
	// ライフサイクルもここが持つ(実装は WorldLifecycle.cpp)。
	//   ・フェーズ : PostDeserialize -> Awake -> Start -> Active / Release の進行
	//   ・親子関係 : 親を消したら子も一緒に後始末を通してから消す
	//   ・GUID     : 保存をまたいで残る識別子からエンティティを引く
	//   ・リソース待ち : 実体が届くまで Start へ進めない
	//==========================================================================================
	class World final
	{
	public:

		~World();

		/// <summary>コピー・ムーブ禁止(システムやシーンがポインタで持つため)</summary>
		World(const World&) = delete;
		World& operator=(const World&) = delete;
		World(World&&) = delete;
		World& operator=(World&&) = delete;

		//==========================================================================================
		// ワールドの寿命
		//==========================================================================================

		/// <summary>フレームの先頭処理 : 予約を反映し、初期化フェーズを1フレームで通しきる</summary>
		void BeginFrame();

		/// <summary>解放 : 後始末のフェーズを通してから全部消す(借りているものは解放フックが返す)</summary>
		void Release();

		/// <summary>
		/// まだ動き出していない(初期化のフェーズの途中で止まっている)エンティティの数。
		/// PostDeserializeTag / AwakeTag / StartTag のどれかを持つもの。シーンの読み込みが済んだかの判定に使う
		/// </summary>
		uint32_t GetPendingStartCount();

		//==========================================================================================
		// エンティティ : 参照
		//==========================================================================================

		/// <summary>全エンティティの住所(未使用の枠も含む。pChunk が nullptr なら空き)</summary>
		const std::vector<EntityLocation>& GetEntityList() const;

		/// <summary>生存しているエンティティの数</summary>
		UINT GetAliveEntityCount() const;

		/// <summary>
		/// 今このワールドで生きているか。
		/// フレームやシーンをまたいで ID を持ち越す側(エディターなど)は、中身を引く前に必ず確かめること
		/// </summary>
		bool IsAliveEntity(const Entity& a_entity);

		/// <summary>住所の取得 : 居なければ空の住所</summary>
		const EntityLocation& GetLocation(const Entity& a_entity) const;

		/// <summary>住所からエンティティを引く : 空の住所なら INVALID_ENTITY</summary>
		const Entity& GetEntity(const EntityLocation& a_location) const;

		/// <summary>
		/// GUID からエンティティを探す。
		/// 索引(GUID → Entity)を引く。新しいエンティティが来たフレームは最初の呼び出しで作り直す。
		/// 索引が引けない・古いときは全件を舐めて探す。
		/// 索引を書き換えるので、メインスレッドからだけ呼ぶこと(ジョブタスクの中では呼ばない)
		/// </summary>
		Entity GetEntity(const Core::GUID& a_guid);

		/// <summary>シグネチャの取得 : 居なければ空</summary>
		Signature GetSignature(const Entity& a_entity) const;

		// コンポーネントを持っているか(未登録の型・居ないエンティティは false)
		template<typename Comp>
		bool HasComponent(const Entity& a_entity);
		bool HasComponent(const Entity& a_entity, const ComponentTypeID& a_comptype);

		//==========================================================================================
		// エンティティ : 生成・削除
		//==========================================================================================

		/// <summary>初期値付き生成の予約(プレハブの実体化など)</summary>
		void ReserveCreateEntityWithData(const Signature& a_sig, ComponentDataMap a_dataMap);

		/// <summary>その場で作る : 反復(ForEach / システム)の外でだけ呼ぶこと</summary>
		Entity CreateEntity(const Signature& a_sig);

		/// <summary>
		/// 解放の予約 : 削除はすべてここを通す。
		/// 次の BeginFrame で ActiveTag が外れて Release フェーズが走り、そのまま削除される。
		/// 借りているものを返してから消えるので、寿命切れの弾や撃破された敵で各種プールが漏れない
		/// </summary>
		void ReserveReleaseEntity(const Entity& a_entity);

		//==========================================================================================
		// エンティティ : 構成の変更
		//==========================================================================================

		// コンポーネントの付け外しの予約。
		// 追加でデータを渡さなければ既定値(メンバ初期化子)で構築される
		void ReserveAddComponent(ComponentTypeID a_typeID, Entity a_entity, uint8_t* a_pData = nullptr);
		void ReserveRemoveComponent(ComponentTypeID a_typeID, Entity a_entity);

		/// <summary>シグネチャ変更の予約(付け外しをまとめて行う)</summary>
		void ReserveChangeSignature(ChangeEntityCmd a_cmd);

		/// <summary>作り直しの予約 : 後始末を通してから初期化をやり直させる(モデルの差し替えなど)</summary>
		void ReserveRefreshEntity(const Entity& a_entity);

		/// <summary>
		/// 積まれたシグネチャ変更を今すぐ反映する。
		/// 反復が終わった直後に呼べば同じフレームのうちに反映できる。反復中は呼ばないこと
		/// </summary>
		void ApplyReservedChange();

		/// <summary>フェーズのタグを Before から After へ張り替える(予約するだけ)</summary>
		template<typename Before, typename After>
		void AdvanceLifecycle();

		/// <summary>条件付きの張り替え : 述語が false のものは Before のまま残り、次のフレームで再判定される</summary>
		template<typename Before, typename After, typename Pred>
		void AdvanceLifecycle(Pred a_canTransition);

		//==========================================================================================
		// コンポーネント : 型情報
		//==========================================================================================

		// タイプIDの取得 : 未登録なら INVALID_COMPONENTTYPEID
		template<typename Comp>
		ComponentTypeID GetCompTypeID() const;
		ComponentTypeID GetCompTypeID(const std::string& a_name) const;

		// メタ情報(サイズ・名前など)
		const ComponentMeta& GetComponentMetaData(const ComponentTypeID& a_typeID) const;
		const std::vector<ComponentMeta>& GetAllComponentMetaData() const;	// 添え字がタイプID

		/// <summary>シグネチャに立っているコンポーネントの名前一覧(保存用。名前が保存データのキー)</summary>
		std::vector<std::string> GetComponentNames(const Signature& a_sig) const;

		// 付随する処理(構築・保存・編集・解放)
		template<typename Comp>
		const ComponentFunc& GetCompFunc() const;
		const ComponentFunc& GetCompFunc(const ComponentTypeID& a_typeID) const;

		//==========================================================================================
		// コンポーネント : データ
		//==========================================================================================

		/// <summary>単体の参照 : 持っていなければ nullptr</summary>
		template<typename Comp>
		Comp* RefData(const Entity& a_entity);

		/// <summary>単体の参照(バイト列) : 持っていなければ nullptr</summary>
		uint8_t* NRefData(const Entity& a_entity, const ComponentTypeID& a_typeID);

		/// <summary>チャンク内の配列の先頭 : 持っていなければ nullptr</summary>
		template<typename Comp>
		Comp* RefComponentArray(Chunk* a_chunk);

		//==========================================================================================
		// クエリ
		//
		// 指定したコンポーネントをすべて持つチャンクごとに
		//   a_func(Chunk*, uint32_t 要素数, Components*...)
		// を呼ぶ。const を付けた型は読み込み専用の配列で渡る
		//==========================================================================================

		template<typename... Components, typename Func>
		void ForEach(Func a_func);

		/// <summary>除外指定付き : Excludes を1つでも持つものは飛ばす</summary>
		template<typename... Components, typename... Excludes, typename Func>
		void ForEachEx(Func a_func, Exclude<Excludes...>);

		//==========================================================================================
		// システム
		//==========================================================================================

		/// <summary>システムを登録する : System::Init(タスクの登録)を呼ぶ</summary>
		template<typename System>
		void RegisterSystem();

		//------------------------------------------------------------------------------------------
		// タスクの登録
		//
		// Components を持つチャンクごとに a_func(Chunk*, uint32_t, const SystemContext&, Components*...) を呼ぶ。
		// 配列は std::span<Components> でも受けられる(Debug で範囲外を検出する)。
		// const の型は読み込み、それ以外は書き込みとして実行順の依存に数える。
		// a_func は無捕獲のラムダに限る(必要なものは SystemContext から取る)
		//
		// 対象はそのライフサイクルの段階にいるエンティティ。
		// PostDeserialize / Awake / Start / Release は、走るフレームの段も同じ名前に決まっている
		//
		// 戻り値(TaskAccess)で、絞り込みに使わない読み書きと実行順を追加で宣言できる。
		// .OnWorker() を付けるとワーカースレッドで走り、ぶつかるタスクの直前まで待ち合わせない。
		// その場合、宣言したもの以外(構造変更の予約・宣言していないリソース・サービス)には触らないこと。
		// チャンクを分けて同時に回すので、書き込みは自分のチャンクの配列だけにする
		// (別のエンティティは RefData で読むだけ。読む型は TaskAccess::Reads で宣言する)
		//------------------------------------------------------------------------------------------

		template<typename... Components, typename... Excludes, typename Func>
		TaskAccess PostDeserializeTask(const std::string& a_taskName, Func a_func, Exclude<Excludes...> a_ex = {});

		template<typename... Components, typename... Excludes, typename Func>
		TaskAccess AwakeTask(const std::string& a_taskName, Func a_func, Exclude<Excludes...> a_ex = {});

		template<typename... Components, typename... Excludes, typename Func>
		TaskAccess StartTask(const std::string& a_taskName, Func a_func, Exclude<Excludes...> a_ex = {});

		template<typename... Components, typename... Excludes, typename Func>
		TaskAccess ActiveTask(ESystemPhase a_phase, const std::string& a_taskName, Func a_func, Exclude<Excludes...> a_ex = {});

		template<typename... Components, typename... Excludes, typename Func>
		TaskAccess ReleaseTask(const std::string& a_taskName, Func a_func, Exclude<Excludes...> a_ex = {});

		// エンティティ単位の登録 : a_func(Entity, const SystemContext&, Components&...) を1体ごとに呼ぶ。
		// 実行順と Job の扱いは ActiveTask と同じ。
		// RefResource などチャンクごとに1回で済む処理があるタスクと、ボイドのような重いループは
		// ActiveTask のまま書く(Debug では呼び出しが1段増える)
		template<typename... Components, typename... Excludes, typename Func>
		TaskAccess ActiveEachTask(ESystemPhase a_phase, const std::string& a_taskName, Func a_func, Exclude<Excludes...> a_ex = {});

		/// <summary>
		/// カスタムタスク : 自動ループせず a_func(const SystemContext&amp;) を1回呼ぶ。
		/// 中で ForEach を何度も回すときに使う。依存は ReadList / WriteList で宣言する。
		/// リソースの読み書きは戻り値(TaskAccess)で宣言する
		/// </summary>
		template<typename... Read, typename... Write, typename Func>
		TaskAccess CustomTask(ESystemPhase a_phase, const std::string& a_taskName, ReadList<Read...>, WriteList<Write...>, Func a_func);

		/// <summary>フェーズのタスクを実行順に回す</summary>
		void RunSystem(ESystemPhase a_type, float a_dt);

		/// <summary>フェーズごとの実行順(ソート済みのタスク)</summary>
		const std::unordered_map<ESystemPhase, std::vector<SystemTask*>>& GetCompileTaskMap() const;

		//==========================================================================================
		// サービス・リソース
		//
		// サービス : アプリ寿命(シーンをまたぐ)。ワールドを作るときに渡される
		// リソース : ワールド寿命。型ごとに1つだけ持つ
		//==========================================================================================

		EngineServices* RefEngineServices() { return &m_engineServices; }

		/// <summary>登録 : すでにあれば何もしない</summary>
		template<typename ResourceType, typename... Args>
		void AddResource(Args&&... a_args);

		/// <summary>参照(書き換え可) : 無ければ止める</summary>
		template<typename ResourceType>
		ResourceType& RefResource();

		/// <summary>参照(読み取り専用) : 無ければ止める</summary>
		template<typename ResourceType>
		const ResourceType& GetResource() const;

		template<typename ResourceType>
		bool HasResource() const;

		/// <summary>番号からの参照(型を知らない保存・編集の処理用) : 無ければ nullptr</summary>
		void* NRefResource(ResourceTypeID a_id) { return m_resourceStore.NRef(a_id); }

		/// <summary>保存と編集の対象にするリソースの一覧</summary>
		const ResourceMetaRegistry& GetResourceRegistry() const { return *m_pResourceRegistry; }

		//==========================================================================================
		// プロファイラ(任意)
		//
		// 計測だけを行う。持っていなければ計測のフックは呼ばれず負荷もかからない。
		// 見る側(エディター)が必要になったときに付ける
		//==========================================================================================

		/// <summary>付ける : すでにあれば何もしない</summary>
		void EnableProfiler();

		/// <summary>無ければ nullptr</summary>
		ECSWorldProfiler* RefProfiler() { return m_upProfiler.get(); }

	private:

		// プロファイラはワールドの中身を const で読む
		friend class ECSWorldProfiler;

		// ワールドは ECSEngine からだけ作れる
		friend class ECSEngine;

		World(ECSEngine* a_pOwner, ComponentMetaRegistry* a_pComponentRegistry, const ResourceMetaRegistry* a_pResourceRegistry, const EngineServices& a_services);

		//==========================================================================================
		// ライフサイクル(WorldLifecycle.cpp)
		//==========================================================================================

		// エンティティの増減・引っ越しがあったので階層の作り直しを促す
		void OnEntityStructureChanged();

		// 作り直しに回されたエンティティを、後始末を通して初期化へ戻す
		void ApplyReservedRefresh();

		// 解放されるエンティティの子孫にも ReleaseTag を広げる。
		// 親を消したのに子だけ残ると、宙に浮いた武器などが取り残されるので、削除の出口で面倒を見る。
		// BeginFrame の「引っ越し」が済んだ直後(Release フェーズの前)に呼ぶこと
		void PropagateReleaseToChildren();

		// ReleaseTag が付いているものを削除予定へ積む
		void CollectReleasedEntities();

		// GUID の索引を全件から作り直す
		void RebuildGuidIndex();

		// 全件を舐めて GUID を探す(索引が使えないとき)
		Entity FindEntityByScan(const Core::GUID& a_guid);

		// 索引の答えが今も正しいか(生きていて、同じ GUID を持っている)
		bool IsGuidIndexEntryValid(const Entity& a_entity, const Core::GUID& a_guid);

		//==========================================================================================
		// 予約の反映・即時操作
		//
		// 反復中に呼ぶとチャンクの並びが変わるので、BeginFrame / Release の流れからのみ呼ぶ。
		// 即時削除は後始末を通さないので外には出さない(削除の入口は ReserveReleaseEntity)
		//==========================================================================================

		void ApplyReservedCreate();
		void ApplyReservedRemove();

		// 削除の予約 : 後始末を済ませたエンティティを消すための最後の一手
		void ReserveRemoveEntity(const Entity& a_entity);

		// その場で消す / 引っ越す
		void RemoveEntity(const Entity& a_entity);
		void ChangeSignature(const ChangeEntityCmd& a_cmd);

		//==========================================================================================
		// クエリの内部処理
		//==========================================================================================

		// タスクの登録の本体 : Includes で絞り込み、Components の配列を a_func へ渡す。
		// Includes は依存(read / write)に数えない
		template<typename... Components, typename... Includes, typename... Excludes, typename Func>
		TaskAccess RegisterTask(ESystemPhase a_phase, const std::string& a_taskName, Func a_func, Include<Includes...>, Exclude<Excludes...>);

		// a_func の受け方に合わせて呼ぶ : 配列は Components* か std::span<Components> で受けられる。
		// std::span は Debug で範囲外を検出する
		template<typename... Components, typename Func>
		static void InvokeChunkFunc(Func a_func, Chunk* a_pChunk, uint32_t a_count, const SystemContext& a_context, Components*... a_arrays);

		// 型の並びからシグネチャを組む。
		// 未登録の型はビットを立てずに false を返す(立てると範囲外で落ちる)。
		// 絞り込み側で false なら、一致するアーキタイプは存在しない
		template<typename... Comps>
		bool BuildSignature(Signature& a_outSig);

		// キャッシュ付きで集める : 増えたアーキタイプだけ照合し、チャンクが増減したら並べ直す
		template<typename... Components, typename... Excludes>
		const std::vector<Chunk*>& ResolveQuery(QueryCache& a_cache, Exclude<Excludes...> a_ex = {});

		// チャンクごとにコンポーネント配列を揃えて a_invoke(Chunk*, uint32_t, Components*...) を呼ぶ。
		// チャンクを回すループはここにしか書かない
		template<typename... Components, typename Invoke>
		void ForEachChunk(const std::vector<Chunk*>& a_chunkVec, Invoke&& a_invoke);

	private:

		EntityManager			m_entityManager;					// エンティティ(ID とチャンクの実体)
		SystemSchedule			m_systemSchedule;			// システムのタスクと実行順
		SystemRunner			m_systemRunner;				// タスクを回す
		ECSEngine*				m_pOwner = nullptr;				// 作ってくれたエンジン(借り物)
		ComponentMetaRegistry*	m_pComponentRegistry = nullptr;	// コンポーネントの型情報(借り物。持ち主は ECSEngine)
		const ResourceMetaRegistry*	m_pResourceRegistry = nullptr;	// 保存と編集の対象のリソース(借り物。持ち主は ECSEngine)
		EngineServices			m_engineServices = {};		// アプリ寿命のサービス(SystemContext で渡す)
		CommandBuffer			m_commandBuffer;			// 構造変更の予約
		ResourceStore			m_resourceStore;			// ワールド寿命のリソース

		std::unique_ptr<ECSWorldProfiler> m_upProfiler = nullptr;	// 計測(任意。付けたときだけ持つ)

		// GUID → Entity の索引。新しいエンティティが PostDeserialize を通るときに作り直す。
		// 引っ越しでは ID が変わらず、消えたものは引くときに弾かれるので、それでは作り直さない
		std::unordered_map<Core::GUID, Entity> m_guidIndexMap = {};
		bool m_isGuidIndexDirty = true;
	};

	//==============================================================================================
	// エンティティ
	//==============================================================================================

	template<typename Comp>
	inline bool World::HasComponent(const Entity& a_entity)
	{
		return HasComponent(a_entity, ComponentMetaRegistry::GetTypeID<Comp>());
	}

	template<typename Before, typename After>
	inline void World::AdvanceLifecycle()
	{
		AdvanceLifecycle<Before, After>([](Entity) { return true; });
	}

	template<typename Before, typename After, typename Pred>
	inline void World::AdvanceLifecycle(Pred a_canTransition)
	{
		const ComponentTypeID _beforeID = GetCompTypeID<Before>();
		const ComponentTypeID _afterID = GetCompTypeID<After>();

		// どちらかが未登録なら張り替えようがない(ビットを触ると範囲外で落ちる)
		if (!IsValidTypeID(_beforeID) || !IsValidTypeID(_afterID)) return;

		ForEach<Before>(
			[this, _beforeID, _afterID, &a_canTransition](Chunk* a_pChunk, uint32_t a_count, Before*)
			{
				for (uint32_t _i = 0; _i < a_count; ++_i)
				{
					const Entity _entity = a_pChunk->entityData[_i];
					if (!a_canTransition(_entity)) continue;

					Signature _sig = GetSignature(_entity);
					_sig.reset(_beforeID);
					_sig.set(_afterID);

					// 反復中なので予約する
					ReserveChangeSignature({ .entity = _entity, .toSig = _sig });
				}
			}
		);
	}

	//==============================================================================================
	// コンポーネント
	//==============================================================================================

	template<typename Comp>
	inline ComponentTypeID World::GetCompTypeID() const
	{
		// 型ごとの置き場所を読むだけ(typeid やハッシュの検索をしない)
		return ComponentMetaRegistry::GetTypeID<Comp>();
	}

	template<typename Comp>
	inline const ComponentFunc& World::GetCompFunc() const
	{
		return GetCompFunc(ComponentMetaRegistry::GetTypeID<Comp>());
	}

	template<typename Comp>
	inline Comp* World::RefData(const Entity& a_entity)
	{
		return reinterpret_cast<Comp*>(NRefData(a_entity, ComponentMetaRegistry::GetTypeID<Comp>()));
	}

	template<typename Comp>
	inline Comp* World::RefComponentArray(Chunk* a_chunk)
	{
		// const 付きの型でも同じ置き場所を読む
		const ComponentTypeID _typeID = ComponentMetaRegistry::GetTypeID<Comp>();
		return reinterpret_cast<Comp*>(m_entityManager.RefComponentArray(a_chunk, _typeID));
	}

	//==============================================================================================
	// クエリ
	//==============================================================================================

	template<typename... Components, typename Func>
	inline void World::ForEach(Func a_func)
	{
		ForEachEx<Components...>(a_func, Exclude<>{});
	}

	template<typename... Components, typename... Excludes, typename Func>
	inline void World::ForEachEx(Func a_func, Exclude<Excludes...>)
	{
		// 絞り込み側に未登録の型があれば、それを持つエンティティは居ない
		Signature _querySig;
		if (!BuildSignature<Components...>(_querySig)) return;

		// 除外側の未登録の型は誰も持っていないので無視してよい
		Signature _excludeSig;
		BuildSignature<Excludes...>(_excludeSig);

		// チャンクの一覧を作らずに、一致するアーキタイプのチャンクを直接たどる。
		// システムの中(Job を含む)から入れ子で呼ばれるので、共有の置き場は持たない
		for (const auto& _upArchetype : m_entityManager.GetArchetypeVec())
		{
			const Signature& _sig = _upArchetype->signature;
			if ((_sig & _querySig) != _querySig || (_sig & _excludeSig).any()) continue;

			for (Chunk* _pChunk : _upArchetype->chunks)
			{
				if (!_pChunk || _pChunk->count == 0) continue;
				a_func(_pChunk, _pChunk->count, RefComponentArray<Components>(_pChunk)...);
			}
		}
	}

	template<typename... Comps>
	inline bool World::BuildSignature(Signature& a_outSig)
	{
		bool _isAllValid = true;
		(
			[&]()
			{
				const ComponentTypeID _typeID = ComponentMetaRegistry::GetTypeID<Comps>();
				if (IsValidTypeID(_typeID))
				{
					a_outSig.set(_typeID);
				}
				else
				{
					_isAllValid = false;
				}
			}(), ...
		);
		return _isAllValid;
	}

	template<typename... Components, typename... Excludes>
	inline const std::vector<Chunk*>& World::ResolveQuery(QueryCache& a_cache, Exclude<Excludes...>)
	{
		//------------------------------------------------------------------
		// アーキタイプ : 増えた分だけ照合する(アーキタイプは消えないので前回までの結果はそのまま)
		//------------------------------------------------------------------
		bool _isArchetypeAdded = false;
		const uint32_t _archetypeCount = m_entityManager.GetArchetypeCount();
		if (a_cache.checkedArchetypeCount < _archetypeCount)
		{
			// 絞り込み側に未登録の型があれば、それを持つエンティティは居ない。
			// 照合は進めずに空のままにして、型が登録された後に最初から拾い直す
			Signature _querySig;
			if (BuildSignature<Components...>(_querySig))
			{
				// 除外側の未登録の型は誰も持っていないので無視してよい
				Signature _excludeSig;
				BuildSignature<Excludes...>(_excludeSig);

				const size_t _prevCount = a_cache.archetypeVec.size();
				m_entityManager.MatchNewArchetypes(_querySig, _excludeSig, a_cache.checkedArchetypeCount, a_cache.archetypeVec);
				a_cache.checkedArchetypeCount = _archetypeCount;
				_isArchetypeAdded = (a_cache.archetypeVec.size() != _prevCount);
			}
		}

		//------------------------------------------------------------------
		// チャンク : 増減したら、一致済みのアーキタイプから並べ直すだけ(照合はしない)
		//------------------------------------------------------------------
		const uint64_t _generation = m_entityManager.GetArchetypeGeneration();
		if (_isArchetypeAdded || a_cache.IsStale(_generation))
		{
			EntityManager::GatherChunks(a_cache.archetypeVec, a_cache.chunkVec);
			a_cache.generation = _generation;
		}
		return a_cache.chunkVec;
	}

	template<typename... Components, typename Invoke>
	inline void World::ForEachChunk(const std::vector<Chunk*>& a_chunkVec, Invoke&& a_invoke)
	{
		for (Chunk* _chunk : a_chunkVec)
		{
			if (!_chunk || _chunk->count == 0) continue;
			a_invoke(_chunk, _chunk->count, RefComponentArray<Components>(_chunk)...);
		}
	}

	//==============================================================================================
	// システム
	//==============================================================================================

	template<typename... Components, typename Func>
	inline void World::InvokeChunkFunc(Func a_func, Chunk* a_pChunk, uint32_t a_count, const SystemContext& a_context, Components*... a_arrays)
	{
		if constexpr (std::is_convertible_v<Func, void(*)(Chunk*, uint32_t, const SystemContext&, std::span<Components>...)>)
		{
			a_func(a_pChunk, a_count, a_context, std::span<Components>(a_arrays, a_count)...);
		}
		else
		{
			a_func(a_pChunk, a_count, a_context, a_arrays...);
		}
	}

	template<typename... Components, typename... Includes, typename... Excludes, typename Func>
	inline TaskAccess World::RegisterTask(
		ESystemPhase a_phase,
		const std::string& a_taskName,
		Func a_func,
		Include<Includes...>,
		Exclude<Excludes...>
	)
	{
		// システムは状態を持てない。捕獲を許すと登録時の値がシーンをまたいで残る
		static_assert(
			std::is_convertible_v<Func, void(*)(Chunk*, uint32_t, const SystemContext&, Components*...)> ||
			std::is_convertible_v<Func, void(*)(Chunk*, uint32_t, const SystemContext&, std::span<Components>...)>,
			"システムのラムダは無捕獲(ステートレス)にしてください。World などは SystemContext から取得します。"
		);

		SystemTask _task;
		_task.name = a_taskName;

		// const の有無で読み込み / 書き込みに振り分ける
		(
			[&]()
			{
				using _CompType = std::remove_const_t<Components>;

				// 問い合わせ専用のタグは絞り込み条件であってデータではないので、依存に数えない
				if constexpr (!IsQueryOnlyTag_v<_CompType>)
				{
					const ComponentTypeID _typeID = ComponentMetaRegistry::GetTypeID<_CompType>();

					// 型の登録より先にタスクを登録すると未登録のまま来る
					if (!IsValidTypeID(_typeID))
					{
						ENGINE_WARNING("[ECS] %s : 未登録のコンポーネントを依存に含めようとしました (%s)",
							a_taskName.c_str(), std::string(TypeInfo::GetTypeName<_CompType>()).c_str());
						return;
					}

					if constexpr (std::is_const_v<Components>)
					{
						_task.readSig.set(_typeID);
					}
					else
					{
						_task.writeSig.set(_typeID);
					}
				}
			}(), ...
		);

		// World は捕獲せず、実行時に SystemContext から受け取る
		_task.executeFunc = [a_func](SystemTask& a_task, const SystemContext& a_context)
			{
				if (!a_context.pWorld) return;
				World& _world = *a_context.pWorld;

				_world.ForEachChunk<Components...>(
					_world.ResolveQuery<Includes..., Components...>(a_task.query, Exclude<Excludes...>{}),
					[&](Chunk* a_pChunk, uint32_t a_count, auto... a_data)
					{
						InvokeChunkFunc<Components...>(a_func, a_pChunk, a_count, a_context, a_data...);
					}
				);
			};

		// クエリをしてチャンク数を返す処理
		// ワールドが無ければ 0 を返す(何もしない = 誰も待たなくてよい)
		_task.prepareFunc = [](SystemTask& a_task,const SystemContext& a_context) -> uint32_t
			{
				if (!a_context.pWorld) return 0u;
				World& _world = *a_context.pWorld;
				return static_cast<uint32_t>(_world.ResolveQuery<Includes..., Components...>(a_task.query, Exclude<Excludes...>{}).size());
			};

		// クエリ結果のチャンク [begin, end) を処理する関数
		_task.executeRangeFunc = [a_func](SystemTask& a_task, const SystemContext& a_context, uint32_t a_begin, uint32_t a_end)
			{
				if (!a_context.pWorld) return;
				World& _world = *a_context.pWorld;
				for (uint32_t _i = a_begin; _i < a_end; ++_i)
				{
					Chunk* _pChunk = a_task.query.chunkVec[_i];
					if (!_pChunk || _pChunk->count == 0) continue;
					InvokeChunkFunc<Components...>(a_func, _pChunk, _pChunk->count, a_context, _world.RefComponentArray<Components>(_pChunk)...);
				}
			};

		return TaskAccess(m_systemSchedule.AddSystemTask(a_phase, _task, a_taskName));
	}

	template<typename... Read, typename... Write, typename Func>
	inline TaskAccess World::CustomTask(
		ESystemPhase a_phase,
		const std::string& a_taskName,
		ReadList<Read...>,
		WriteList<Write...>,
		Func a_func
	)
	{
		SystemTask _task;
		_task.name = a_taskName;

		// 型の登録より先に呼ばれて未登録のまま来たものは、依存に数えられない
		if (!BuildSignature<Read...>(_task.readSig) || !BuildSignature<Write...>(_task.writeSig))
		{
			ENGINE_WARNING("[ECS] %s : 未登録のコンポーネントを依存に含めようとしました", a_taskName.c_str());
		}

		_task.executeFunc = [a_func](SystemTask&, const SystemContext& a_context)
			{
				a_func(a_context);
			};

		return TaskAccess(m_systemSchedule.AddSystemTask(a_phase, _task, a_taskName));
	}

	//==============================================================================================
	// リソース
	//==============================================================================================

	template<typename ResourceType, typename... Args>
	inline void World::AddResource(Args&&... a_args)
	{
		m_resourceStore.Add<ResourceType>(std::forward<Args>(a_args)...);
	}

	template<typename ResourceType>
	inline ResourceType& World::RefResource()
	{
		return m_resourceStore.Ref<ResourceType>();
	}

	template<typename ResourceType>
	inline const ResourceType& World::GetResource() const
	{
		return m_resourceStore.Get<ResourceType>();
	}

	template<typename ResourceType>
	inline bool World::HasResource() const
	{
		return m_resourceStore.Has<ResourceType>();
	}

	//==============================================================================================
	// システムの登録とライフサイクルごとのタスク
	//==============================================================================================

	template<typename System>
	inline void World::RegisterSystem()
	{
		System::Init(*this);
	}

	template<typename... Components, typename... Excludes, typename Func>
	inline TaskAccess World::PostDeserializeTask(const std::string& a_taskName, Func a_func, Exclude<Excludes...> a_ex)
	{
		return RegisterTask<Components...>(ESystemPhase::PostDeserialize, a_taskName, a_func, Include<PostDeserializeTag>{}, a_ex);
	}

	template<typename... Components, typename... Excludes, typename Func>
	inline TaskAccess World::AwakeTask(const std::string& a_taskName, Func a_func, Exclude<Excludes...> a_ex)
	{
		return RegisterTask<Components...>(ESystemPhase::Awake, a_taskName, a_func, Include<AwakeTag>{}, a_ex);
	}

	template<typename... Components, typename... Excludes, typename Func>
	inline TaskAccess World::StartTask(const std::string& a_taskName, Func a_func, Exclude<Excludes...> a_ex)
	{
		return RegisterTask<Components...>(ESystemPhase::Start, a_taskName, a_func, Include<StartTag>{}, a_ex);
	}

	template<typename... Components, typename... Excludes, typename Func>
	inline TaskAccess World::ActiveTask(ESystemPhase a_phase, const std::string& a_taskName, Func a_func, Exclude<Excludes...> a_ex)
	{
		return RegisterTask<Components...>(a_phase, a_taskName, a_func, Include<ActiveTag>{}, a_ex);
	}

	template<typename... Components, typename... Excludes, typename Func>
	inline TaskAccess World::ActiveEachTask(ESystemPhase a_phase, const std::string& a_taskName, Func /*a_func*/, Exclude<Excludes...> a_ex)
	{
		// 無捕獲のラムダは型だけから作れるので、1体ごとの呼び出しに関数ポインタを通さずに済む
		static_assert(
			std::is_class_v<Func> && std::is_convertible_v<Func, void(*)(Entity, const SystemContext&, Components&...)>,
			"ActiveEachTask には無捕獲のラムダ (Entity, const SystemContext&, Components&...) を渡してください。"
		);
		static_assert((!std::is_empty_v<Components> && ...), "タグは1体ごとの引数にできません。ActiveTask で受けてください。");

		return ActiveTask<Components...>(
			a_phase,
			a_taskName,
			[](Chunk* a_pChunk, uint32_t a_count, const SystemContext& a_context, Components*... a_arrays)
			{
				Func _func{};
				for (uint32_t _i = 0; _i < a_count; ++_i)
				{
					_func(a_pChunk->entityData[_i], a_context, a_arrays[_i]...);
				}
			},
			a_ex
		);
	}

	template<typename... Components, typename... Excludes, typename Func>
	inline TaskAccess World::ReleaseTask(const std::string& a_taskName, Func a_func, Exclude<Excludes...> a_ex)
	{
		return RegisterTask<Components...>(ESystemPhase::Release, a_taskName, a_func, Include<ReleaseTag>{}, a_ex);
	}
}
