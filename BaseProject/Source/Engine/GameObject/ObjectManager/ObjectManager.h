#pragma once

#include "Engine/GameObject/BaseObject/BaseObject.h"
#include "Engine/GameObject/ObjectHierarchy/ObjectHierarchy.h"

#include <nlohmannJSON/json.hpp>	// プレハブの中身を受け取る

namespace Engine::GameObject
{
	class ObjectMetaRegistry;

	// オブジェクトの実体の置き場
	using ObjectPool = Pool::ItemPool<std::unique_ptr<BaseObject>, ObjectHandle>;

	/// <summary>
	/// 更新の段 : シーンが毎フレームこの順に呼ぶ
	/// </summary>
	enum class EUpdatePhase : uint8_t
	{
		PreUpdate,
		Update,
		PostUpdate,
		PreDraw,
		Draw,
		PostDraw
	};

	/// <summary>
	/// ECS と相性の悪いオブジェクト(スクリーン UI・進行役など)の実体と寿命を持つクラス。シーンに持たせる
	/// </summary>
	/// <remarks>
	/// 実体はプールに置き、外へはハンドル(ObjectHandle)で渡す。
	/// 消えた相手を指すハンドルは世代で弾かれるので、生ポインタを持ち越すより安全。
	/// 親子のつながりと更新の並びはヒエラルキーが持ち、付け替えはここの SetParent だけで行う。
	///
	/// 1フレームの流れ(シーンから呼ぶ)
	///   BeginFrame : 消える札の立ったもの(と子孫)を消し、初期化の残りを通す
	///   PreUpdate / Update / PostUpdate / PreDraw / Draw / PostDraw : ヒエラルキーの並び(親 → 子)で回す
	///
	/// 足したものはその場で初期化(PostDeserialize -> Awake -> Start)を通す。
	/// 読み込みは全員を並べ終えてから通す(ObjectSerializer)
	/// </remarks>
	class ObjectManager
	{
	public:

		/// <summary>
		/// コンストラクタ
		/// </summary>
		/// <param name="a_pWorld">同じシーンの ECS ワールド。ObjectContext に載せて各オブジェクトへ配る</param>
		explicit ObjectManager(Engine::ECS::World* a_pWorld);
		~ObjectManager();
		NON_COPYABLE_NON_MOVABLE(ObjectManager);

		//-------------------------------------------------------------
		// シーンから呼び出される必要がある順次処理
		//-------------------------------------------------------------

		/// <summary>
		/// フレームの初めに呼び出す。
		/// オブジェクトの消去と、足されたものの初期化を担当
		/// </summary>
		void BeginFrame(float a_dt);
		/// <summary> 事前更新 </summary>
		void PreUpdate(float a_dt);
		/// <summary> 更新 </summary>
		void Update(float a_dt);
		/// <summary> 事後更新 </summary>
		void PostUpdate(float a_dt);
		/// <summary> 描画まえ更新 </summary>
		void PreDraw(float a_dt);
		/// <summary> 描画命令を出す </summary>
		void Draw(float a_dt);
		/// <summary> 描画されたあと更新 </summary>
		void PostDraw(float a_dt);

		//-------------------------------------------------------------
		// オブジェクトの追加
		//-------------------------------------------------------------

		/// <summary>
		/// オブジェクトを足す。新しい GUID を発行し、その場で初期化を通す
		/// </summary>
		/// <param name="a_parentHandle">親(無効なら根)</param>
		/// <returns>足したもののハンドル</returns>
		template<typename T>
		ObjectHandle AddObject(ObjectHandle a_parentHandle = {});

		/// <summary>
		/// 登録済みのタイプIDから足す(エディターの Add Object 用)。その場で初期化を通す
		/// </summary>
		/// <returns>足したもののハンドル(作れなければ無効なハンドル)</returns>
		ObjectHandle AddObjectByTypeID(uint32_t a_typeID, ObjectHandle a_parentHandle = {});

		//-------------------------------------------------------------
		// 参照
		//-------------------------------------------------------------

		/// <summary>
		/// ハンドルから実体を引く(消えていれば nullptr)
		/// </summary>
		/// <remarks>const 版の名前が GetObject でないのは、Windows のマクロ(GetObjectW)とぶつかるため</remarks>
		BaseObject* RefObject(ObjectHandle a_handle);
		const BaseObject* GetBaseObject(ObjectHandle a_handle) const;

		/// <summary>
		/// ハンドルから T を引く(消えている・型が違うなら nullptr)
		/// </summary>
		template<typename T>
		T* RefObjectAs(ObjectHandle a_handle);

		/// <summary>
		/// GUID からハンドルを引く(保存した参照の解決用)。無ければ無効なハンドル
		/// </summary>
		ObjectHandle FindHandleByGUID(const Core::GUID& a_guid) const;

		/// <summary>
		/// GUID から実体を引く(保存した参照の解決用)。無ければ nullptr
		/// </summary>
		BaseObject* FindByGUID(const Core::GUID& a_guid) const;

		/// <summary>
		/// 管理しているもの全員(ヒエラルキーの並び : 根ごとに「根 → その子孫」)の写し
		/// </summary>
		/// <remarks>写しなので、回している途中に足し引きされても壊れない</remarks>
		std::vector<BaseObject*> GetObjects() const;

		/// <summary>
		/// そのハンドルの相手がまだ居るか
		/// </summary>
		bool IsAlive(ObjectHandle a_handle) const { return m_upObjectPool.IsValid(a_handle); }

		/// <summary>
		/// そのポインタが今このマネージャーの管理下にあるか
		/// </summary>
		/// <remarks>
		/// エディターは選択中のオブジェクトを生ポインタで覚えているので、触る前にここで確かめる。
		/// アドレスの一致だけを見るので、相手が消えていても安全に判定できる
		/// </remarks>
		bool IsManaged(const BaseObject* a_pObject) const;

		//-------------------------------------------------------------
		// 親子 : ハンドルだけで扱う(中身はヒエラルキー)
		//-------------------------------------------------------------

		/// <summary>
		/// 親を付け替える(無効なハンドルで根へ戻す)。親子を書き換える口はここだけ
		/// </summary>
		/// <param name="a_isKeepWorld">true なら見た目の置き場所が変わらないようにローカルを直す(読み込みは false)</param>
		/// <returns>輪ができる・相手が居ないときは付け替えずに false</returns>
		bool SetParent(ObjectHandle a_childHandle, ObjectHandle a_parentHandle, bool a_isKeepWorld = true);

		/// <summary> 親(根・未登録なら無効なハンドル) </summary>
		ObjectHandle GetParent(ObjectHandle a_handle) const { return m_upHierarchy->GetParent(a_handle); }

		/// <summary> 子の一覧(付けた順) </summary>
		const std::vector<ObjectHandle>& GetChildren(ObjectHandle a_handle) const { return m_upHierarchy->GetChildren(a_handle); }

		/// <summary> a_handle が a_ancestorHandle の下(子・孫)に居るか。自分自身は含まない </summary>
		bool IsDescendantOf(ObjectHandle a_handle, ObjectHandle a_ancestorHandle) const { return m_upHierarchy->IsDescendantOf(a_handle, a_ancestorHandle); }

		/// <summary>
		/// 親子の読み取り(ヒエラルキー表示など)
		/// </summary>
		const ObjectHierarchy& GetHierarchy() const { return *m_upHierarchy; }

		//-------------------------------------------------------------
		// シリアライズ・デシリアライズ : 中身は ObjectSerializer
		//-------------------------------------------------------------

		/// <summary>
		/// 管理しているオブジェクトを全員保存する / 読み込んで足す(読み込みはその場で初期化まで通す)
		/// </summary>
		void Archive(Persistence::Archive& a_ar);

		/// <summary>
		/// a_rootHandle とその下を、シーンと同じ並びで書き出す(根の親は書かない)
		/// </summary>
		void SavePrefab(ObjectHandle a_rootHandle, Persistence::Archive& a_ar);

		/// <summary>
		/// プレハブを置く
		/// </summary>
		/// <param name="a_prefabJson">SavePrefab で書いた中身</param>
		/// <param name="a_parentHandle">根を付ける親(無効なら根のまま)</param>
		/// <returns>置いた根(置けなければ無効なハンドル)</returns>
		/// <remarks>中に居る全員の GUID を振り直す。中どうしの参照も新しい GUID へ付け替わる</remarks>
		ObjectHandle InstantiatePrefab(const nlohmann::json& a_prefabJson, ObjectHandle a_parentHandle);

		//-------------------------------------------------------------
		// その他
		//-------------------------------------------------------------

		/// <summary>
		/// オブジェクトへ配っている束(エディターから DrawInspector などを呼ぶときに渡す)
		/// </summary>
		ObjectContext& RefObjectContext() { return m_objContext; }

		//-------------------------------------------------------------
		// 読み込み(ObjectSerializer)から使う
		//-------------------------------------------------------------

		/// <summary>
		/// 作った実体をプールへ入れ、GUID の対応表とヒエラルキーへ登録する(初期化は待ちに積むだけ)
		/// </summary>
		/// <remarks>GUID はそのまま使う(発行しない)。初期化は全員を並べ終えてから RunInitPhases で通す</remarks>
		ObjectHandle Register(std::unique_ptr<BaseObject> a_upObject, ObjectHandle a_parentHandle);

		/// <summary>
		/// 初期化の待ちに積まれたものを PostDeserialize -> Awake -> Start と進める
		/// </summary>
		/// <remarks>
		/// 1フェーズごとに全員を回すので、「相手がまだ前のフェーズを通っていない」状態で次に入らない。
		/// 初期化の中で足されたものは、同じ呼び出しの次の周で通す
		/// </remarks>
		void RunInitPhases();

		/// <summary>
		/// GUID を持たないものへ発行する(保存で親の GUID を書く前に、全員へ行き渡らせる)
		/// </summary>
		void IssueMissingGUIDs();

	private:

		/// <summary>
		/// 全オブジェクトを巡回して isExpired が立っていたら、子孫ごと消去する
		/// </summary>
		void IsExpiredCheck();

		/// <summary>
		/// 段を1つ回す : ヒエラルキーの並び(浅い順)で、初期化を通し終えた(Active)ものだけ呼ぶ
		/// </summary>
		/// <remarks>
		/// 並びは段の頭でだけ作り直す。段の途中で足した・付け替えたものは次の段から回る
		/// </remarks>
		void ExecutePhase(EUpdatePhase a_phase, float a_dt);

		// 1つのオブジェクトの、その段の処理を呼ぶ
		static void ExecuteObject(BaseObject& a_object, EUpdatePhase a_phase, ObjectContext& a_context);

		// そのハンドルの相手のワールド行列(居なければ単位行列)
		Math::Matrix CalcWorldMatrixOf(ObjectHandle a_handle) const;

		// 型とタイプIDの対応表(ワールドのサービスから引く。無ければ nullptr)
		const ObjectMetaRegistry* GetObjectMetaRegistry() const;

	private:

		// オブジェクトへ配る束
		ObjectContext m_objContext = {};

		// オブジェクト管理 : ハンドルは長いので省略する
		ObjectPool m_upObjectPool;

		// 更新順序管理：親子関係
		std::unique_ptr<ObjectHierarchy> m_upHierarchy = nullptr;

		// GUID からハンドルを引くための対応表
		std::unordered_map<Core::GUID, ObjectHandle> m_guidMap = {};

		// 初期化を通していないもの(足した順)
		std::vector<ObjectHandle> m_pendingInitHandles = {};
	};

	template<typename T>
	inline ObjectHandle ObjectManager::AddObject(ObjectHandle a_parentHandle)
	{
		// ベースオブジェクトの継承がされているかのチェック
		static_assert(std::is_base_of_v<BaseObject, T>);

		// 実体の型を刻むため CreateObject を通す
		std::unique_ptr<BaseObject> _upObject = CreateObject<T>();

		// 新規GUIDを発行
		Core::GUID _guid = {};
		_guid.Create();
		_upObject->SetGUID(_guid);

		const ObjectHandle _handle = Register(std::move(_upObject), a_parentHandle);
		RunInitPhases();
		return _handle;
	}

	template<typename T>
	inline T* ObjectManager::RefObjectAs(ObjectHandle a_handle)
	{
		return Core::TypeInfo::Cast<T>(RefObject(a_handle));
	}
}
