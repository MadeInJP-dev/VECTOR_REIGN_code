#pragma once

#include "Engine/GameObject/BaseObject/BaseObject.h"
#include "Engine/GameObject/ObjectHierarchy/ObjectHierarchy.h"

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
	/// オブジェクトのライフタイム管理・実体保持・段ごとの呼び出しを担当
	/// 親子のつながりと更新の並びはヒエラルキーが持つ
	/// </summary>
	/// <remarks>
	/// 実体はプールに置き、外へはハンドル(ObjectHandle)で渡す。
	/// 消えた相手を指すハンドルは世代で弾かれるので、生ポインタを持ち越すより安全。
	///
	/// 1フレームの流れ(シーンから呼ぶ)
	///   BeginFrame : 消える札の立ったもの(と子孫)を消し、足されたものの初期化を通す
	///   PreUpdate / Update / PostUpdate / PreDraw / Draw / PostDraw : ヒエラルキーの並びで回す
	///
	/// 足すのはいつでもよいが、初期化(PostDeserialize -> Awake -> Start)は次の BeginFrame で通る。
	/// (読み込みだけは全員を並べ終えたその場で通す)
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
		// オブジェクトの追加要求
		//-------------------------------------------------------------

		/// <summary>
		/// オブジェクトを足す。新しい GUID を発行する
		/// </summary>
		/// <param name="a_parentHandle">親(無効なら根)</param>
		/// <returns>足したもののハンドル。初期化は次の BeginFrame で通る</returns>
		template<typename T>
		ObjectHandle AddObject(ObjectHandle a_parentHandle = {});

		/// <summary>
		/// 登録済みのタイプIDから足す(エディターの Add Object 用)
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
		ObjectHandle FindByGUID(const Core::GUID& a_guid) const;

		/// <summary>
		/// そのハンドルの相手がまだ居るか
		/// </summary>
		bool IsAlive(ObjectHandle a_handle) const { return m_upObjectPool.IsValid(a_handle); }

		//-------------------------------------------------------------
		// 親子 : 中身はヒエラルキーへ任せる
		//-------------------------------------------------------------

		/// <summary>
		/// 親を付け替える(無効なハンドルで根へ戻す)
		/// </summary>
		/// <returns>輪ができる・相手が居ないときは付け替えずに false</returns>
		bool SetParent(ObjectHandle a_childHandle, ObjectHandle a_parentHandle);

		/// <summary>
		/// 親子の読み取り(ヒエラルキー表示など)
		/// </summary>
		const ObjectHierarchy& GetHierarchy() const { return *m_upHierarchy; }

		//-------------------------------------------------------------
		// シリアライズ・デシリアライズ
		//-------------------------------------------------------------

		/// <summary>
		/// オブジェクトマネージャーはシーンが保持する
		/// 現在管理しているすべてのオブジェクトを保存、読込を行う
		/// </summary>
		/// <remarks>
		/// 1体ぶんの形は GameObjectManager と同じ(TypeIndex / GUID / ParentGUID / Data / Base)。
		/// 読み込みは全員を並べ終えてから親をつなぎ、その場で初期化を通す
		/// </remarks>
		void Archive(Persistence::Archive& a_ar, const ObjectMetaRegistry* a_pObjMetaRegistry);

		//-------------------------------------------------------------
		// その他
		//-------------------------------------------------------------

		/// <summary>
		/// オブジェクトへ配っている束(エディターから DrawInspector などを呼ぶときに渡す)
		/// </summary>
		ObjectContext& RefObjectContext() { return m_objContext; }

	private:

		//-------------------------------------------------------------
		// オブジェクト管理
		//-------------------------------------------------------------

		/// <summary>
		/// 実体をプールへ入れ、GUID の対応表とヒエラルキーへ登録する(初期化は待ちに積む)
		/// </summary>
		ObjectHandle Register(std::unique_ptr<BaseObject> a_upObject, ObjectHandle a_parentHandle);

		/// <summary>
		/// 全オブジェクトを巡回して isExpired が立っていたら、子孫ごと消去する
		/// </summary>
		void IsExpiredCheck();

		/// <summary>
		/// 初期化の待ちに積まれたものを PostDeserialize -> Awake -> Start と進める
		/// </summary>
		/// <remarks>
		/// 1フェーズごとに全員を回すので、「相手がまだ前のフェーズを通っていない」状態で次に入らない。
		/// 初期化の中で足されたものは、同じ呼び出しの次の周で通す
		/// </remarks>
		void RunInitPhases();

		/// <summary>
		/// 段を1つ回す : ヒエラルキーの並び(浅い順)で、初期化を通し終えた(Active)ものだけ呼ぶ
		/// </summary>
		/// <remarks>
		/// 並びは段の頭でだけ作り直す。段の途中で足した・付け替えたものは次の段から回る
		/// </remarks>
		void ExecutePhase(EUpdatePhase a_phase, float a_dt);

		// 1つのオブジェクトの、その段の処理を呼ぶ
		static void ExecuteObject(BaseObject& a_object, EUpdatePhase a_phase, ObjectContext& a_context);

		//-------------------------------------------------------------
		// シリアライズ・デシリアライズ
		//-------------------------------------------------------------

		// 読み込んだ1体ぶんの、つなぐ前の親の情報(親は全員を読み終えてからつなぐ)
		struct LoadedLink
		{
			ObjectHandle handle = {};
			Core::GUID parentGUID = {};
		};

		void SaveRecords(Persistence::Archive& a_ar, const ObjectMetaRegistry& a_objMetaRegistry);
		std::vector<LoadedLink> LoadRecords(Persistence::Archive& a_ar, const ObjectMetaRegistry& a_objMetaRegistry);

		// 1体ぶんの基底の値(名前など)
		static void ArchiveBase(Persistence::Archive& a_ar, std::string& a_name);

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

		return Register(std::move(_upObject), a_parentHandle);
	}

	template<typename T>
	inline T* ObjectManager::RefObjectAs(ObjectHandle a_handle)
	{
		return Core::TypeInfo::Cast<T>(RefObject(a_handle));
	}
}
