#pragma once

namespace Engine { struct EngineServices; }

namespace Engine::ECS
{
	class World;
}

namespace Engine::GameObject
{
	class ObjectManager;
	class BaseObject;

	/// <summary>
	/// 引数で持たせる
	///
	/// オブジェクト側からシングルトンを名指ししなくて済むように、
	/// シーン生成時にマネージャーへ差し込んだものをここで配る。
	/// (システム側の SystemContext と同じ考え方)
	/// </summary>
	struct ObjectContext
	{
		float dt = 0.0f;

		// 自分が属するシーンのECSワールド
		Engine::ECS::World* pWorld = nullptr;

		// アプリ寿命のサービス群(グラフィックス・リソース・オプションなど)
		Engine::EngineServices* pServices = nullptr;

		// 自分を持っているマネージャー。
		// オブジェクト同士を GUID で参照する(FindByGUID)ときに使う。
		// シングルトンを名指ししないための経路なので、必ずここから引くこと
		ObjectManager* pObjectManager = nullptr;

		/// <summary>
		/// フレームの番号(ObjectManager::BeginFrame を通るたびに1つ進む)
		/// </summary>
		/// <remarks>
		/// PreUpdate で全員から集めて Update で答えを見る、といった
		/// 「1フレームだけ有効な集計」を持つ側が、作り直すきっかけに使う。
		/// (UI のカーソルの当たり判定は App 側の UIManager がこれを見ている。
		///  以前はその集計そのものをここに持っていたが、UI の都合なのでエンジンから外した)
		/// </remarks>
		uint64_t frameIndex = 0;
	};

	/// <summary>
	/// シーンビューのギズモ編集用にエディターから渡す情報。
	/// (エディター側の型に依存させたくないので、ここでは生の行列とビューポート情報だけを持つ)
	/// </summary>
	struct ObjectGizmoContext
	{
		Math::Matrix viewMat = {};		// カメラのビュー行列
		Math::Matrix projMat = {};		// カメラのプロジェクション行列

		Math::Vector2 viewportPos = {};			// シーンビュー画像の左上(スクリーン絶対座標, px)
		Math::Vector2 viewportSize = {};		// シーンビュー画像の表示サイズ(px)
	};

	/// <summary>
	/// 初期化フェーズ
	/// </summary>
	/// <remarks>
	/// ECSのシステム分類(PostDeserialize / Awake / Start)と同じ並び。
	/// 生成したオブジェクトはこの順に1つずつ通り、通し終えたものが Active になる。
	/// 進めるのは ObjectManager::RunInitPhases で、フェーズごとに全員を回すので
	/// 「相手がまだ前のフェーズを通っていない」状態で次に入ることがない。
	/// </remarks>
	enum class EObjectInitPhase : uint8_t
	{
		PostDeserialize,	// 生成直後 : まだ1つも通っていない
		Awake,
		Start,
		Active,				// 3つとも通し終えた(以降は Update だけ)
	};

	//=======================================================================
	// 全オブジェクトに継承させる基底クラス
	// 
	// 以下のものをもっている
	//	オブジェクトの名前
	//	存在フラグ : trueにしたら次フレームの初めにオブジェクトが消去される
	//	インスタンスGUID(シーン保存時に発行し、読み込み時の参照解決に使う)
	//	親と子(子は親の行列に追従する)。親が居なければ根
	//	自身の処理ステート
	//=======================================================================
	class BaseObject
	{
	public:

		// 実体の型を辿るための連鎖の根(Core::TypeInfo)
		ENGINE_TYPE_CHAIN_ROOT(BaseObject);

		BaseObject() = default;
		virtual ~BaseObject() = default;

		//----------------------------------------------------------------------------
		// ライフサイクル
		//----------------------------------------------------------------------------
		/// <summary> 自分のデータだけで完結する整え直しを置く場所 </summary>
		virtual void PostDeserialize(ObjectContext&) {}
		/// <summary> リソースの要求、コンテキストから受け取る </summary>
		virtual void Awake(ObjectContext&) {}
		/// <summary> 他のオブジェクトを当てにしてよいのはここから </summary>
		virtual void Start(ObjectContext&) {}
		virtual void Release(ObjectContext&) {}

		virtual void PreUpdate(ObjectContext&) {}
		virtual void Update(ObjectContext&) {}
		/// <summary> 全員の Update が済んでから呼ばれる。他のオブジェクトが Update で入れた値を、並びに頼らずに受け取れる </summary>
		virtual void PostUpdate(ObjectContext&) {}
		virtual void Draw(ObjectContext&) {}

		//----------------------------------------------------------------------------
		// シリアライズ
		//----------------------------------------------------------------------------
		virtual void Archive(Persistence::Archive&, ObjectContext&) {}

		//----------------------------------------------------------------------------
		// エディター
		//----------------------------------------------------------------------------
		virtual const char* GetEditorName() const { return "GameObject"; }
		virtual void DrawInspector(ObjectContext&) {}
		virtual bool DrawGizmo(const ObjectGizmoContext&, ObjectContext&) { return false; }

		//=======================================================================
		// 表示の切り替え
		//=======================================================================

		/// <summary>
		/// 表示するか
		/// </summary>
		/// <remarks>
		/// 出し入れに対応していないオブジェクトでは何も起きない(既定は常に表示)。
		///
		/// ここに置いてあるのは、進行役(HomeSequence など)が
		/// 「このGUIDのものを出す/隠す」と束ねるときに、
		/// 相手が UI なのか別の進行役なのかを知らずに済ませるため。
		/// 型ごとに dynamic_cast を並べると、出し入れできる種類を増やすたびに
		/// 束ねる側を直すことになる。
		/// </remarks>
		virtual bool IsVisible() const { return true; }
		virtual void SetVisible(bool /*a_isVisible*/) {}

		//=======================================================================

		/// <summary>
		/// 次フレームの初めにこのオブジェクトを破棄するよう要求する。
		/// </summary>
		void ReserveDestroy() { m_isExpired = true; }

		bool IsExpired() const { return m_isExpired; }

		//=======================================================================
		// GUID : インスタンスの一意識別子(シーン内でこのGUIDから実体を引ける)
		//=======================================================================
		void SetGUID(const Core::GUID& a_guid) { m_guid = a_guid; }
		const Core::GUID& GetGUID() const { return m_guid; }

		//=======================================================================
		// ハンドル : 刻むのは ObjectManager(足したとき)
		//=======================================================================
		const Handle<BaseObject>& GetHandle() const { return m_handle; }
		void SetHandle(const Handle<BaseObject>& a_handle) { m_handle = a_handle; }

		//=======================================================================
		// 名前 : ヒエラルキーに出す名前(保存される)
		//=======================================================================
		const std::string& GetName() const { return m_name; }
		void SetName(const std::string& a_name) { m_name = a_name; }

		// 一覧に出す名前 : 名前を付けていなければクラス名(GetEditorName)
		const char* GetDisplayName() const { return m_name.empty() ? GetEditorName() : m_name.c_str(); }

		//=======================================================================
		// 初期化フェーズ : 進めるのは ObjectManager
		//=======================================================================
		EObjectInitPhase GetInitPhase() const { return m_initPhase; }
		void SetInitPhase(EObjectInitPhase a_phase) { m_initPhase = a_phase; }

		//=======================================================================
		// 親子 : ハンドルで持つ(正本は ObjectManager のヒエラルキー)
		//
		// 子は親の行列に追従する(ワールド行列 = 自分のローカル行列 × 親のワールド行列)。
		// 付け替えは ObjectManager::SetParent だけ。相手の実体はマネージャーから引く(RefObject)。
		// 親が消えると子も一緒に消えるので、消えた相手を指すハンドルは世代で弾かれる
		//=======================================================================

		// 親(居なければ無効なハンドル = 根)
		Handle<BaseObject> GetParentHandle() const;

		// 子の一覧(付けた順)
		const std::vector<Handle<BaseObject>>& GetChildHandles() const;

		// 自分を持っているマネージャー(足される前は nullptr)。刻むのは ObjectManager(足したとき)
		// Ref は const の関数からも呼べる(持っているのはマネージャーへの参照で、自分の中身ではないため)
		const ObjectManager* GetObjectManager() const { return m_pObjectManager; }
		ObjectManager* RefObjectManager() const { return m_pObjectManager; }
		void SetObjectManager(ObjectManager* a_pObjectManager) { m_pObjectManager = a_pObjectManager; }

		//=======================================================================
		// 行列
		//=======================================================================

		/// <summary>
		/// ローカル行列 : 親から見た自分の置き場所
		/// </summary>
		/// <remarks>
		/// 置き場所を持たないもの(進行役など)は単位行列のままで、子へは親の行列がそのまま伝わる。
		/// 置き場所を持つ派生(UI のアンカーなど)が自分の値から組み立てて返す
		/// </remarks>
		virtual Math::Matrix CalcLocalMatrix() const { return Math::Matrix::Identity(); }

		/// <summary>
		/// ワールド行列 : 自分のローカル行列に、根までの親の行列を順に掛けたもの
		/// </summary>
		/// <remarks>
		/// 持ち越さずに呼ぶたびに組み立てる。UI は Update の中で置き場所を差し替える
		/// (一覧の並べ直しなど)ので、覚えておくと同じフレームの子が1フレーム遅れて付いてくるため。
		/// 親子の深さは数段なので、毎回辿っても軽い
		/// </remarks>
		Math::Matrix CalcWorldMatrix() const;

		/// <summary>
		/// 親のワールド行列が変わるとき、ワールドでの置き場所が変わらないよう自分のローカルを直す
		/// </summary>
		/// <param name="a_oldParentWorld">これまでの親のワールド行列(親が居なければ単位行列)</param>
		/// <param name="a_newParentWorld">これからの親のワールド行列(親が居なければ単位行列)</param>
		/// <remarks>
		/// 付け替え(ObjectManager::SetParent)と、ローカルで持つ前の古いシーンの読み込み(ObjectSerializer)から呼ばれる。
		/// 置き場所を持たないものは何もしなくてよい
		/// </remarks>
		virtual void RebaseLocal(const Math::Matrix& /*a_oldParentWorld*/, const Math::Matrix& /*a_newParentWorld*/) {}

		//=======================================================================
		// 実体の型
		//
		// RTTI を使わないので、生成したときに実体の型を刻んでおく(CreateObject)。
		// 型の変換は TypeInfo::Cast<T>(pObject) で行う
		//=======================================================================
		const TypeInfo::TypeChain* GetTypeChain() const { return m_pTypeChain; }

		// 実体の型を刻む。呼ぶのは CreateObject だけ
		void SetTypeChain(const TypeInfo::TypeChain* a_pTypeChain) { m_pTypeChain = a_pTypeChain; }

	private:

		// 実体の型の連鎖
		const TypeInfo::TypeChain* m_pTypeChain = TypeInfo::GetTypeChain<BaseObject>();

		// 個別の識別情報
		std::string m_name;					// 名前
		Core::GUID m_guid = {};				// インスタンスGUID(シーン保存時に発行し、読み込み時の参照解決に使う)
		Handle<BaseObject> m_handle = {};	// 生成時に自身に発行されたハンドル

		// 現在の状態
		bool m_isExpired = false;			// 存在フラグ : trueにしたら次フレームの初めにオブジェクトが消去される
		EObjectInitPhase m_initPhase = EObjectInitPhase::PostDeserialize;	// どこまで初期化を通したか。生成直後は何も通っていない
		
		// 自分を持っているマネージャー
		ObjectManager* m_pObjectManager = nullptr;
	};

	/// <summary>
	/// オブジェクトを生成する。実体はかならずここで作ること
	/// </summary>
	/// <remarks>
	/// 実体の型を刻むのはここだけ。make_unique で直接作ると
	/// 実体の型が BaseObject のままになり、保存も TypeInfo::Cast も効かなくなる
	/// </remarks>
	template<typename T>
	std::unique_ptr<T> CreateObject()
	{
		static_assert(std::is_base_of_v<BaseObject, T>, "T は BaseObject を継承している必要があります");

		auto _upObject = std::make_unique<T>();
		static_cast<BaseObject*>(_upObject.get())->SetTypeChain(TypeInfo::GetTypeChain<T>());
		return _upObject;
	}
}
