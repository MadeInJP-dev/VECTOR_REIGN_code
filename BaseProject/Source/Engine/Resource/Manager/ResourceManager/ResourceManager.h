#pragma once

#include "Core/Debug/DebugLog.h"

// アセットデータベース
#include "Engine/Resource/Manager/AssetDatabase/AssetDatabase.h"

// 各リソース
#include "Engine/Resource/Data/Particles/ParticlesAsset.h"

// 読み込みの文脈(読み方の表 Internal/ResourceReaders.h は ResourceManager.cpp だけが読む)
#include "Engine/Resource/Common/ResourceBuildContext.h"

// 持つ型のうち、Engine::Resource の外に居るもの
#include "Engine/Graphics/RenderingPipeline/RenderingPipelineAsset/RenderingPipelineAsset.h"
#include "Engine/Graphics/Animation/Animator/Animator.h"

// 持つ型の一覧と、型からアセットの種別を引く表(各リソースの型が見えている必要がある)
#include "ResourceTypeList.h"

// 非同期ロードの実行先
#include "Engine/JobSystem/JobSystem.h"

// 読み込みの場(リソースの寿命を決めるまとまり)
#include "Engine/Resource/Common/LoadScope.h"

namespace Engine::Resource
{
	//==========================================================================================
	// リソース1件の状態
	//
	// スロット(プールの添え字)ごとに1つ持つ。
	//
	// ロードの流れ :
	//   1) 先着1本が空の実体でスロットを押さえ、Loading にしてハンドルを確定させる
	//   2) 中身ができる前でもハンドルは呼び出し元へ返せる
	//   3) ビルドし終えたところで Ready / Failed に切り替わる
	//
	// 2) があるため、ハンドルを持っていても中身が使えるとは限らない。
	// 触る前に必ず IsReady() を見ること。
	//
	// 片付け(SweepUnusedAll)は Loading のスロットを触らないので、
	// 組み立ての途中でビルド先を引き抜かれることはない。
	//==========================================================================================
	enum class EResourceState
	{
		Empty,			// リソースが空
		Loading,		// 読込中
		Ready,			// 使用可能
		Failed			// 読込失敗,使用不可
	};

	/// <summary>
	/// スロット1件分の付随情報
	///
	/// 中身をすべてアトミックにしてあるので、スロットの本数が変わらない限り
	/// 共有ロックのまま複数スレッドから更新できる。
	/// 実体は個別に確保して配列には unique_ptr で並べる :
	/// こうしておくと本数を増やしても既存スロットのアドレスが動かないため、
	/// 一度取り出したスロットへのポインタが他スレッドの追加で無効にならない
	/// リソース1件を型を問わずに指す鍵(種別・添え字・世代)
	///
	/// 依存の記録に使う。世代まで持つので、捨てたあとに同じ添え字が別のリソースへ
	/// 使い回されても取り違えない
	/// </summary>
	struct ResourceKey
	{
		EAssetType	type = EAssetType::Unknown;
		uint16_t	index = 0;
		uint16_t	generation = 0;

		bool operator==(const ResourceKey&) const = default;

		/// <summary>
		/// 1つの整数にまとめる(集合に入れるため)
		/// </summary>
		/// <returns>種別・添え字・世代を詰めた値</returns>
		uint64_t Pack() const
		{
			return (static_cast<uint64_t>(type) << 32) | (static_cast<uint64_t>(index) << 16) | generation;
		}
	};

	struct ResourceSlot
	{
		std::atomic<EResourceState>	state = EResourceState::Empty;	// リソースの状態

		//------------------------------------------------------------------------------------------
		// ビルドを誰かが引き受けたか(TryClaimBuild で先着1本だけが立てる)
		//
		// RequestLoad はジョブを積むだけで、ジョブが走るまでは誰も組み立てていない。
		// その間に LoadImmediate で待つ側が寝ると、ワーカーが全員待ちでふさがったとき
		// 積まれたジョブを回す者がいなくなり、全員が止まる。
		// そこで「組み立てる直前に担当を取る」ことにし、まだ誰も取っていなければ待つ側が自分で組み立てる。
		// 遅れて走ったジョブは取れないので何もしない。待つのは、誰かが実際に組み立てている間だけになる
		//------------------------------------------------------------------------------------------
		std::atomic<bool>			isBuildClaimed = false;

		// このリソースを読んだ場(LoadScope.h)。読み込みを頼まれるたびに、そのときの場が足される。
		// 片付けでは、生きている場に1つも属さないものを捨てる
		std::atomic<LoadScopeMask>	scopeMask = 0;

		//------------------------------------------------------------------------------------------
		// このリソースを組み立てる間に読んだもの(依存)
		//
		// モデルの中のメッシュ・マテリアル、マテリアルのテクスチャ、フォントのアトラスなど。
		// 片付けでは、生きているものから依存をたどった先も生きているとみなす。
		// 別の場が後から同じモデルを読んでも、記録されるのはモデルの場だけなので、
		// 中身を残すにはここをたどる必要がある
		//------------------------------------------------------------------------------------------
		std::mutex					dependencyMutex;
		std::vector<ResourceKey>	dependencies = {};
	};

	/// <summary>
	/// 片付け1回ぶんの手がかり
	///
	/// 先に全部の型を見て「生きているもの」の集合を作り、それに入っていないものを型ごとに捨てる
	/// </summary>
	struct SweepContext
	{
		std::unordered_set<uint64_t> aliveKeySet = {};		// 場と依存で生きているとされたもの(ResourceKey::Pack)
		size_t freedCount = 0;								// 捨てた数(ログに出す)
	};

	/// <summary>
	/// 型ごとの管理データ
	///
	/// ワーカースレッドからロードを流す前提のため、4つの領域それぞれに守りを入れてある。
	///
	///   pool          : AtomicItemPool が自前でロックを持つ
	///   cache         : cacheMutex で保護 (loadingCondition も同じロック)
	///   slots         : slotMutex は「本数」だけを守る。中身の更新はアトミックに任せる
	///
	/// 「いま読み込み中か」はスロットの状態(Loading)がそのまま印になるので、
	/// 別途 in-flight の一覧は持たない。
	///
	/// ロック順序は cacheMutex -&gt; (pool / slotMutex) の一方向のみ。
	/// 逆向きに取る経路を作らないこと
	/// </summary>
	template<typename T>
	struct ResourceData
	{
		Pool::AtomicItemPool<T>						pool;					// リソース

		std::unordered_map<Core::GUID, Handle<T>>	cache = {};				// GUID to Handle
		mutable std::mutex							cacheMutex;				// cache を守る
		std::condition_variable						loadingCondition;		// 読み込み完了の通知

		std::vector<std::unique_ptr<ResourceSlot>>	slots = {};				// スロットごとの状態
		mutable std::shared_mutex					slotMutex;				// slots の本数を守る
	};

	// 型の一覧から、型ごとの管理データを並べたタプルを作る
	template<typename List>
	struct ResourceDataTuple;
	template<typename... Ts>
	struct ResourceDataTuple<TypeList<Ts...>>
	{
		using Type = std::tuple<ResourceData<Ts>...>;
	};

	/// <summary>リソースの管理のみ</summary>
	class ResourceManager
	{
	public:

		/// <summary>解放</summary>
		void Release();

		// アセットデータベース : 持ち主はこのクラス。
		// 使う側はここを直接呼ばず、コンテキストに載ったポインタから引くこと
		AssetDatabase& RefAssetDatabase() { return *m_upAssetDatabase; }
		const AssetDatabase& GetAssetDatabase() const { return *m_upAssetDatabase; }

		/// <summary>
		/// 非同期ロードの実行先を登録する
		///
		/// ResourceManager 側からエンジンのシングルトンを直接引かないよう、
		/// 起動時に外から渡す。ジョブシステムを止める前に必ず nullptr を入れ直すこと
		/// </summary>
		void SetJobSystem(Thread::JobSystem* a_pJobSystem)
		{
			m_pJobSystem.store(a_pJobSystem, std::memory_order_release);
		}

		/// <summary>
		/// サウンドの読み込み先(オーディオエンジン)を登録する
		///
		/// SoundEffect はオーディオエンジンから作るので、ローダーへコンテキストで渡す。
		/// オーディオエンジンを壊す前に nullptr を入れ直すこと
		/// </summary>
		void SetAudioEngine(DirectX::AudioEngine* a_pAudioEngine)
		{
			m_pAudioEngine.store(a_pAudioEngine, std::memory_order_release);
		}

		/// <summary>
		/// プレハブの読み込みが型を引くワールドの持ち主を登録する
		///
		/// プレハブはコンポーネント名から型を引き直すので、今のシーンのワールドが要る。
		/// シーンを全部解放した後は nullptr を入れ直すこと
		/// </summary>
		void SetSceneManager(Scene::SceneManager* a_pSceneManager)
		{
			m_pSceneManager.store(a_pSceneManager, std::memory_order_release);
		}

		/// <summary>
		/// リソースの読み込みを要求する : 呼び出しスレッドは待たない
		///
		/// 空ならスロットだけ押さえてジョブへ流し、読込中・読込済みなら何もしない。
		/// どの場合もハンドルは即座に返る。
		///
		/// 返ったハンドルは「まだ中身が空」の可能性があるため、
		/// 実体を触る前に必ず IsReady() を見ること。
		///
		/// ジョブシステムが未登録の場合のみ、その場で同期的に読む
		/// </summary>
		/// <param name="a_guid">アセットのGUID</param>
		template<typename T>
		inline Handle<T> RequestLoad(const Core::GUID& a_guid);

		/// <summary>
		/// 読み込みを要求して、ハンドルを書き込む : 実体の到着は待たない
		/// </summary>
		/// <remarks>
		/// GUID が空・読めなかったときは空のハンドルになる。
		/// コンポーネントのように「GUID を持ち、ハンドルは引き直せる覚え書き」の側が使う
		/// </remarks>
		/// <param name="a_outHandle">書き込み先</param>
		/// <param name="a_guid">アセットのGUID</param>
		template<typename T>
		inline void RequestLoad(Handle<T>& a_outHandle, const Core::GUID& a_guid);

		/// <summary>
		/// リソースの読み込み : 実体ができるまで呼び出しスレッドを待たせる
		///
		/// 同じGUIDを複数スレッドが同時に要求した場合、実際に読むのは先着1本だけで、
		/// 後続は完了を待って同じハンドルを受け取る。
		/// 違うGUIDどうしは並行して読まれる。
		///
		/// 返った時点で必ず Ready(または Failed)になっているので、
		/// 「今すぐ実体が要る」経路はこちらを使う。
		/// メインスレッドを止めたくない経路は RequestLoad() へ移すこと
		/// </summary>
		/// <param name="a_guid">アセットのGUID</param>
		/// <param name="a_pBuildContext">
		/// ビルドコンテキスト。
		/// モデルのように複数のリソースをまとめて読むときは、呼び出し元でバッチを開いて渡すこと。
		/// 省略した場合はロード側がその場でバッチを開くため、リソース1個ごとにキューへの実行が走る。
		/// </param>
		template<typename T>
		inline Handle<T> LoadImmediate(const Core::GUID& a_guid, const ResourceBuildContext* a_pBuildContext = nullptr);

		/// <summary>
		/// 読み込んで、ハンドルを書き込む : 実体ができるまで待つ
		/// </summary>
		/// <remarks>GUID が空・読めなかったときは空のハンドルになる</remarks>
		/// <param name="a_outHandle">書き込み先</param>
		/// <param name="a_guid">アセットのGUID</param>
		/// <param name="a_pBuildContext">ビルドコンテキスト(省略可)</param>
		template<typename T>
		inline void LoadImmediate(Handle<T>& a_outHandle, const Core::GUID& a_guid, const ResourceBuildContext* a_pBuildContext = nullptr);

		/// <summary>
		/// 型を知らないまま読み込みを要求する : 型はアセットデータベースの種別から引く
		/// </summary>
		/// <remarks>
		/// シーンの先読みのように、GUIDの並びだけを持っている側のための入口。
		/// 読んだものは今の場(LoadScope.h)の持ち物になる。
		///
		/// 待つかどうかは種別で決まる。ほかの場所で非同期に読まれている種別
		/// (Model / Texture / EffectAsset / Font)だけジョブへ流し、残りはその場で読み切る。
		/// プレハブはワールドを引きながら読むので、ワーカーへ流すと
		/// 呼び出し元とは別のシーンのワールドを掴みかねない。
		/// </remarks>
		/// <returns>読み込める種別だったら true(読み込みの成否ではない)</returns>
		bool RequestLoadByGUID(const Core::GUID& a_guid);

		/// <summary>
		/// 型を知らないまま状態を取得する : 型はアセットデータベースの種別から引く
		/// </summary>
		/// <remarks>
		/// 先読みの進み具合を数えるためのもの。まだ要求していなければ Empty。
		/// 読めない種別・消えたアセットは、もう届かないので Failed を返す
		/// </remarks>
		EResourceState GetStateByGUID(const Core::GUID& a_guid);

		/// <summary>
		/// ジョブへ流して、まだ読み終わっていないリソースの数
		/// </summary>
		/// <remarks>
		/// シーンの読み込みの進み具合に使う(モデルの到着待ちの間もバーを進めるため)。
		/// どのシーンが頼んだものかは区別しない
		/// </remarks>
		uint32_t GetInFlightLoadCount() const { return m_inFlightLoadCount.load(std::memory_order_acquire); }

		//------------------------------------------------------------------------------------------
		// 読み込み要求の記録
		//
		// 記録している間に要求されたGUIDを、初めて要求された順に重複なく溜める。
		// シーンの先読み一覧を作るためのもの(SceneManager が開いてから閉じるまで回す)。
		//
		// ・読込済みのものを要求し直した場合も数える
		//     前のシーンから持ち越したものも「このシーンが使った」ものなので
		// ・ローダーの中から読まれたもの(モデルの中のメッシュなど)は数えない
		//     持ち主を先読みすれば一緒に読まれるため。一覧には持ち主だけが並ぶ
		//
		// 記録は同時に1つだけ。ワーカースレッドからの要求も拾う
		//------------------------------------------------------------------------------------------
		void BeginRecordRequests();							// 記録を始める(前回の残りは捨てる)
		std::vector<Core::GUID> EndRecordRequests();		// 記録を止めて、溜まったGUIDを受け取る

		/// <summary>リソースの追加 : 出来上がったものを預かる(今の場の持ち物になる)</summary>
		template<typename T>
		Handle<T> Add(T&& a_resource);

		/// <summary>
		/// キャッシュにも追加されるアセットのデータ追加用関数
		/// </summary>
		/// <typeparam name="T">型</typeparam>
		/// <param name="a_resource">リソースの実態(std::move()必須)</param>
		/// <param name="a_guid">アセットの読み込み時GUID</param>
		/// <returns>保存されたラインタイムハンドル</returns>
		template<typename T>
		Handle<T> AddResourceAndGUID(T&& a_resource,const Core::GUID& a_guid);

		/// <summary>リソースの削除</summary>
		template<typename T>
		void Remove(const Handle<T>& a_handle);

		//------------------------------------------------------------------------------------------
		// 寿命について
		//
		// 持ち主はハンドルだけを持ち、返さなくてよい。寿命は読み込みの場(LoadScope.h)で決まる :
		// 読み込みを頼んだときの場に記録され、片付け(SweepUnusedAll)で生きている場から
		// たどれないものが捨てられる。捨てられたあとの古いハンドルで引いても nullptr が返るだけなので、
		// 持ち主は GUID から引き直せばよい
		//------------------------------------------------------------------------------------------

		/// <summary>
		/// リソースの取得
		///
		/// 取得はハンドル経由に限定している。
		/// 添え字だけで引く口を用意すると、スロットが再利用されていたときに
		/// 世代の食い違いを検出できず、別のリソースを黙って掴んでしまう。
		///
		/// 返るポインタは他スレッドの追加では壊れないが、
		/// 同じリソースの Remove / スイープには勝てない。
		/// 使う瞬間にここで引き直し、ローカルの外へ持ち出さないこと
		/// </summary>
		template<typename T>
		const T* Get(const Handle<T>& a_handle)const;
		template<typename T>
		T* Ref(const Handle<T>& a_handle);

		//------------------------------------------------------------------------------------------
		// リソースの状態
		//------------------------------------------------------------------------------------------

		/// <summary>
		/// ハンドルが指すリソースの状態を取得する
		/// 無効ハンドル(未登録・世代違い)は Empty を返す
		/// </summary>
		template<typename T>
		EResourceState GetState(const Handle<T>& a_handle);

		/// <summary>
		/// GUIDからリソースの状態を取得する : まだ読んでいないものは Empty
		/// </summary>
		template<typename T>
		EResourceState GetState(const Core::GUID& a_guid);

		/// <summary>
		/// 状態を書き換える
		/// ロード側が Loading -> Ready / Failed を通知するのに使う
		/// </summary>
		template<typename T>
		void SetState(const Handle<T>& a_handle, EResourceState a_state);

		/// <summary>
		/// 使用可能か : ハンドルが有効で、かつ読み込みが終わっているか
		/// 中身を触る前にこれを見ること(読込中/失敗のリソースを掴まないため)
		/// </summary>
		template<typename T>
		bool IsReady(const Handle<T>& a_handle);

		/// <summary>
		/// 型ごとの管理データを丸ごと破棄する
		/// プールを空にしただけだとキャッシュとスロットの記録が残り、
		/// 同じインデックス・世代が再利用されたときに別リソースを掴んでしまうため、
		/// 必ずまとめて捨てる
		/// </summary>
		template<typename T>
		void ReleaseData();

		/// <summary>
		/// 使われなくなったリソースを全プールから片付ける
		/// </summary>
		/// <remarks>
		/// 生きている読み込みの場からたどれないものだけを破棄する。呼ぶのはシーンの切れ目。
		/// 場が終わった瞬間に捨てないのは、重ねたシーンを外すたびに読み直しが走るのを避けるため。
		/// </remarks>
		void SweepUnusedAll();

		//------------------------------------------------------------------------------------------
		// 読み込みの場(LoadScope.h)
		//
		// 場を作るのも外すのもメインスレッド。場の番号は 1〜63 を使い回す(0 はエンジンの場)
		//------------------------------------------------------------------------------------------

		/// <summary>
		/// 場を作る
		/// </summary>
		/// <param name="a_name">ログに出す名前</param>
		/// <returns>場の番号(空きが無ければエンジンの場を返し、警告を出す)</returns>
		LoadScopeID CreateLoadScope(const std::string& a_name);

		/// <summary>
		/// 場を外す : その場だけが読んだものは、次の片付けで捨てられる
		/// </summary>
		/// <param name="a_id">CreateLoadScope で受け取った番号(エンジンの場は外せない)</param>
		void ReleaseLoadScope(LoadScopeID a_id);

		/// <summary>
		/// キャッシュアクセス
		///
		/// 参照ではなく値で返す :
		/// マップの中身への参照を返すと、他スレッドの登録・削除で足元が崩れる
		/// </summary>
		template<typename T>
		Handle<T> GetCache(const Core::GUID& a_guid);
		template<typename T>
		Core::GUID GetCache(const Handle<T>& a_handle);

		/// <summary>すでに読み込まれているかのチェック</summary>
		template<typename T>
		bool Has(const Core::GUID& a_guid);

		/// <summary>ハンドルの有効チェック</summary>
		template<typename T>
		bool IsValid(const Handle<T>& a_handle);

	private:

		// このスレッドでいま入っているビルド(BuildIntoSlot)の深さ
		// 0 でなければローダーの中からの要求。読み込み要求の記録で、
		// 持ち主に付いて読まれるもの(モデルの中のメッシュなど)を外すのに使う
		static int& BuildDepth() noexcept
		{
			thread_local int _depth = 0;
			return _depth;
		}

		// 遅いフレームの記録に出す名前 : ファイルパス(引けなければ GUID)。
		// ローダーの中から読まれたもの(モデルの中のメッシュなど)は深さのぶん字下げする
		std::string MakeHitchLoadLabel(const Core::GUID& a_guid) const;

		// アセットデータベースの種別から型を引き、a_func(std::type_identity<T>) を呼ぶ
		// .cpp の中でだけ使うので定義も .cpp に置く
		template<typename Func>
		bool VisitAssetType(const Core::GUID& a_guid, Func&& a_func);

		// 持っている型ごとに a_func(std::type_identity<T>) を呼ぶ(並びは ManagedResourceTypes の順)
		template<typename Func>
		static void ForEachResourceType(Func&& a_func) { ForEachType(ManagedResourceTypes{}, std::forward<Func>(a_func)); }

		// 読み込み要求を1件記録する(記録中のときだけ呼ばれる)
		void RecordRequest(const Core::GUID& a_guid);

		// 読み込み要求をシーンマネージャーの「使ったアセットの記録」へ流す(ローダーの中の要求も含む)
		void ReportAssetUsage(const Core::GUID& a_guid);

		// まだ読まれていないアセットの要求を、今の場と一緒にシーンマネージャーの「先読み漏れ」へ流す
		void ReportUncachedRequest(const Core::GUID& a_guid);

		// 今の場をスロットへ記録する(読み込みを頼まれたとき・出来上がったものを預かったとき)
		template<typename T>
		void MarkLoadScope(const Handle<T>& a_handle);

		// このスレッドで組み立て中のリソースがあれば、その依存として記録する
		template<typename T>
		void RecordDependency(const Handle<T>& a_handle);

		// ハンドルから鍵を作る
		template<typename T>
		static ResourceKey MakeResourceKey(const Handle<T>& a_handle);

		// このスレッドで組み立て中のリソース(入れ子になるので積む)
		static std::vector<ResourceKey>& BuildStack() noexcept
		{
			thread_local std::vector<ResourceKey> _stack = {};
			return _stack;
		}

		// 生きているものに印を付ける : 生きている場に属すもの・読込中のもの・片付けない種別から、依存をたどる
		void CollectAliveKeys(SweepContext& a_context);

		// 1つの型の片付け : a_context の生きているものの集合に入っていないものを捨てる
		template<typename T>
		void SweepUnusedInContext(SweepContext& a_context);

		// スロットを、指定の添え字まで伸ばす
		// 伸ばす必要がないときは共有ロックだけで抜ける。
		// 実体は個別確保なので、伸ばしても既に配られたスロットのアドレスは動かない
		template<typename T>
		void EnsureSlot(uint16_t a_index);

		// スロットの取り出し
		// 返るポインタは ReleaseData / Release まで有効
		// 戻り値 : 範囲外なら nullptr
		template<typename T>
		ResourceSlot* RefSlot(uint16_t a_index);

		// GUIDに対応するスロットを押さえる
		// まだ無ければ空の実体で新規に確保し、Loading にしてからキャッシュへ載せる。
		// 状態を先に立ててから公開しないと、中身も状態もできていないハンドルが
		// 他スレッドから見えてしまう
		template<typename T>
		Handle<T> RequestSlot(const Core::GUID& a_guid, bool& a_outIsOwner);

		// 押さえておいたスロットへ実体をビルドして流し込む
		// 終わったところで Ready / Failed に切り替え、待っているスレッドを起こす
		// 本体は ResourceManager.cpp(持つ型の分だけ実体化する。種別ごとの読み方をここに見せないため)
		template<typename T>
		void BuildIntoSlot(const Core::GUID& a_guid, const Handle<T>& a_handle, const ResourceBuildContext* a_pBuildContext);

		// 押さえたスロットのビルドを引き受ける(先着1本だけが true を受け取る)
		// true を受け取ったら必ず BuildIntoSlot を呼ぶこと(呼ばないと Loading のまま残り、待つ側が起きない)
		// 戻り値 : 自分が組み立てるなら true。ほかの誰かが組み立て中・組み立て済みなら false
		template<typename T>
		bool TryClaimBuild(const Handle<T>& a_handle);

		// 対象スロットが Loading でなくなるまで待つ
		// 担当を取れなかった(=誰かが実際に組み立てている)ときだけ呼ぶこと
		template<typename T>
		void WaitUntilLoaded(const Handle<T>& a_handle);

		// キャッシュ追加
		template<typename T>
		void RegisterCache(const Handle<T>& a_handle, const Core::GUID& a_guid);

		// テンプレート特殊化された内部データを参照するための関数
		template<typename T>
		const ResourceData<T>& GetData() const;

		// テンプレート特殊化された内部データを参照するための関数
		template<typename T>
		ResourceData<T>& RefData();

		// プールの取得
		template<typename T>
		const Pool::AtomicItemPool<T>& GetPool() const;
		template<typename T>
		Pool::AtomicItemPool<T>& RefPool();

	private:

		// 各リソースの実体プール : 型の一覧(ResourceTypeList.h の ManagedResourceTypes)から作る
		ResourceDataTuple<ManagedResourceTypes>::Type m_resourceDataTuple;

		// 非同期ロードの実行先 : 未登録なら同期で読む
		std::atomic<Thread::JobSystem*> m_pJobSystem = nullptr;

		// サウンドの読み込み先 : 未登録ならサウンドは空のまま
		std::atomic<DirectX::AudioEngine*> m_pAudioEngine = nullptr;

		// プレハブの読み込みが型を引くワールドの持ち主 : 未登録ならプレハブは空のまま
		std::atomic<Scene::SceneManager*> m_pSceneManager = nullptr;

		// ジョブへ流して読み終わっていない数(RequestLoad で増え、ジョブの終わりで減る)
		std::atomic<uint32_t> m_inFlightLoadCount = 0;

		// 生きている場 : エンジンの場(0)はずっと立っている
		std::atomic<LoadScopeMask> m_liveScopeMask = ToLoadScopeMask(PERSISTENT_LOAD_SCOPE);
		std::array<std::string, MAX_LOAD_SCOPE_COUNT> m_scopeNameArray = {};		// ログに出す名前
		LoadScopeID m_nextScopeID = 1;												// 次に探し始める番号(使い回しを遅らせる)

		// 読み込み要求の記録 : 記録中かどうかだけはロック無しで見る(記録していない間の要求を遅くしない)
		std::atomic<bool>				m_isRecordingRequests = false;
		std::mutex						m_recordMutex;							// 下の2つを守る
		std::vector<Core::GUID>			m_recordedGUIDVec = {};					// 初めて要求された順
		std::unordered_set<Core::GUID>	m_recordedGUIDSet = {};					// 重複を弾く

		// GUIDとファイルパスの対応表。
		// ロードはGUIDから実ファイルを引くので、引く側(このクラス)が持ち主になる
		std::unique_ptr<AssetDatabase> m_upAssetDatabase = nullptr;

	//------------------------------------------------------------------------------------------
	// 生成と所有
	//
	// 持ち主は MainEngine(unique_ptr)。使う側はコンテキスト
	// (EngineServices / PassContext / ResourceBuildContext)のポインタから引くこと
	//------------------------------------------------------------------------------------------
	public:

		ResourceManager();
		~ResourceManager();
		NON_COPYABLE_NON_MOVABLE(ResourceManager);
	};
}

// テンプレートの実装 : 宣言だけで読めるように、中身は .inl へ分けてある
#include "Engine/Resource/Manager/ResourceManager/ResourceManager.inl"
