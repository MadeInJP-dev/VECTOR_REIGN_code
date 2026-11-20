#pragma once

namespace Engine::GameObject
{
	class BaseObject;
	struct ObjectContext;

	// オブジェクトを指すハンドル : 消えた相手を指していても世代で見分けられる
	using ObjectHandle = Handle<BaseObject>;

	// オブジェクトの実体の置き場(持ち主は ObjectManager)
	using ObjectPool = Pool::ItemPool<std::unique_ptr<BaseObject>, ObjectHandle>;

	/// <summary>
	/// 更新の段 : ObjectManager が毎フレームこの順に呼ぶ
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
	/// ゲームオブジェクトの親子関係を一括で管理するクラス
	/// </summary>
	/// <remarks>
	/// 実体は持たず、ハンドルどうしのつながりだけを持つ(実体は ObjectManager のプール)。
	/// 更新の順は「根 → 子 → 孫」の階層ごとの並び(m_updateLayers)で決める。
	/// 親が子より先に回るので、子は同じフレームの親の結果を見られる。
	///
	/// つながりを変えても並びはすぐには作り直さず、札(m_isLayerDirty)を立てるだけにする。
	/// 作り直すのは次の段を回す頭なので、段の途中で親子を変えても回している並びは壊れない
	/// </remarks>
	class ObjectHierarchy
	{
	public:

		// 1つのオブジェクトのつながり
		struct Node
		{
			ObjectHandle parentHandle = {};					// 親(無効なら根)
			std::vector<ObjectHandle> childHandles = {};	// 子(付けた順 = ヒエラルキーに出す順)
		};

	public:

		ObjectHierarchy() = default;
		~ObjectHierarchy() = default;
		NON_COPYABLE_NON_MOVABLE(ObjectHierarchy);

		//-------------------------------------------------------------
		// 登録・解除 : ObjectManager が実体の追加・削除と一緒に呼ぶ
		//-------------------------------------------------------------

		/// <summary>
		/// オブジェクトを登録する : 生成された直後に ObjectManager から呼ばれる
		/// </summary>
		/// <param name="a_selfHandle">自分のハンドル</param>
		/// <param name="a_parentHandle">親のハンドル : ないのならルートになる</param>
		void Register(ObjectHandle a_selfHandle, ObjectHandle a_parentHandle = {});

		/// <summary>
		/// オブジェクトを外す : 親の子一覧から抜け、子は根になる
		/// </summary>
		/// <remarks>子も一緒に消すかは ObjectManager が決める(先に CollectDescendants で集める)</remarks>
		void Unregister(ObjectHandle a_selfHandle);

		/// <summary>
		/// 全部外す(シーンの終わり)
		/// </summary>
		void Clear();

		//-------------------------------------------------------------
		// 親子
		//-------------------------------------------------------------

		/// <summary>
		/// 親を付け替える(無効なハンドルで根へ戻す)
		/// </summary>
		/// <returns>未登録・自分自身や子孫を親にしようとした(輪ができる)ときは付け替えずに false</returns>
		bool ConnectParent(ObjectHandle a_selfHandle, ObjectHandle a_parentHandle);

		/// <summary>
		/// 親(根・未登録なら無効なハンドル)
		/// </summary>
		ObjectHandle GetParent(ObjectHandle a_selfHandle) const;

		/// <summary>
		/// 子の一覧(未登録なら空)
		/// </summary>
		const std::vector<ObjectHandle>& GetChildren(ObjectHandle a_selfHandle) const;

		/// <summary>
		/// 根の一覧(登録した順)
		/// </summary>
		const std::vector<ObjectHandle>& GetRoots() const { return m_rootHandles; }

		/// <summary>
		/// a_selfHandle が a_ancestorHandle の下(子・孫)に居るか。自分自身は含まない
		/// </summary>
		bool IsDescendantOf(ObjectHandle a_selfHandle, ObjectHandle a_ancestorHandle) const;

		/// <summary>
		/// 子・孫を、根から下りる順に集める(自分は含まない)
		/// </summary>
		void CollectDescendants(ObjectHandle a_selfHandle, std::vector<ObjectHandle>& a_outHandles) const;

		/// <summary>
		/// 登録済みか
		/// </summary>
		bool IsRegistered(ObjectHandle a_selfHandle) const { return m_hierarchyNodeMap.contains(a_selfHandle); }

		//-------------------------------------------------------------
		// 更新
		//-------------------------------------------------------------

		/// <summary>
		/// 段を1つ回す : 階層の浅い順に、初期化を通し終えた(Active)ものだけ呼ぶ
		/// </summary>
		/// <param name="a_objectPool">実体の置き場(ハンドルから引く)</param>
		/// <param name="a_phase">回す段</param>
		/// <param name="a_context">オブジェクトへ配る束</param>
		void ExecutePhase(ObjectPool& a_objectPool, EUpdatePhase a_phase, ObjectContext& a_context);

		/// <summary>
		/// 更新の並び(階層ごと)。並びが古ければ作り直してから返す
		/// </summary>
		/// <remarks>保存の並び(親が子より前)にも使う</remarks>
		const std::vector<std::vector<ObjectHandle>>& GetUpdateLayers();

	private:

		// 自分の Node(未登録なら nullptr)
		Node* RefNode(ObjectHandle a_handle);
		const Node* GetNode(ObjectHandle a_handle) const;

		// 親の子一覧(親が無効なら根の一覧)から外す / 足す
		void DetachFromParent(ObjectHandle a_selfHandle, Node& a_node);
		void AttachToParent(ObjectHandle a_selfHandle, Node& a_node, ObjectHandle a_parentHandle);

		// 札が立っていれば、根から下りて階層ごとの並びを作り直す
		void RebuildUpdateLayersIfDirty();

		// 1つのオブジェクトの、その段の処理を呼ぶ
		static void ExecuteObject(BaseObject& a_object, EUpdatePhase a_phase, ObjectContext& a_context);

	private:

		// 親子関係
		std::unordered_map<ObjectHandle, Node> m_hierarchyNodeMap = {};

		// 親がいないルートオブジェクトの配列
		std::vector<ObjectHandle> m_rootHandles = {};

		// 更新順序 : 階層ごとに配列にする
		std::vector<std::vector<ObjectHandle>> m_updateLayers = {};

		// 親子が変わって、更新の並びを作り直す必要があるか
		bool m_isLayerDirty = false;
	};
}
