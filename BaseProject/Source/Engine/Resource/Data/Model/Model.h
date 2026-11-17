#pragma once

#include "Engine/Resource/Data/Material/Material.h"
#include "Engine/Resource/Data/Animation/Animation.h"
#include "Engine/Resource/Data/Mesh/Mesh.h"
#include "Engine/Resource/Data/Node/Node.h"
#include "Engine/Resource/Data/Model/ModelPartIndex.h"

namespace Engine::Resource
{
	class ResourceManager;

	//=============================================================================
	// モデルの元データ(GTLF,FBXなど)からとれる情報で構成できるモデルデータ
	//=============================================================================
	struct ModelData
	{
		// モデル名
		std::string name;

		// マテリアル
		std::vector<Material>		MaterialVec;		// マテリアル
		std::vector <Mesh> 			MeshVec;			// メッシュ
		std::vector <AnimationData>	AnimationVec;		// アニメーション

		// ノード
		std::vector<Node>							originalNodes;			// 全ノード配列
		std::vector<int>							rootNodeIndices;			// Rootノード
		std::vector<int>							boneNodeIndices;			// ボーンノード
		std::vector<int>							meshNodeIndices;			// メッシュが存在するノード
		std::vector<int>							collisionMeshNodeIndices;	// 子リジョンメッシュが存在するノード
		std::vector<int>							drawMeshNodeIndices;		// 描画するノード
	};

	//=============================================================================
	// エディターで設定するモデルにあとから追加できる項目
	//=============================================================================
	struct ModelOptionData
	{
		std::vector<int>							effectMeshNodeIndices;		// ダメージエフェクトを炊かせるノード
	};

	/// 追加設定の保存・読込(.mdl の末尾。LOD の後ろ)
	/// 読込時は、設定が何も無ければ無効のまま
	void ArchiveModelOption(Persistence::Archive& a_ar, std::optional<ModelOptionData>& a_option);

	//=============================================================================
	// モデル描画時用キャッシュデータ
	//=============================================================================
	struct ModelDrawCommand
	{
		uint16_t		nodeIndex = 0;			// モデル内のローカルノード番号
		MeshIndex		meshIndex = {};			// 描画するメッシュ(モデルの中の番号。実体は Model::GetMesh で引く)
		MaterialIndex	materialIndex = {};		// マテリアルの枠(モデルの中の番号。実体は Model::GetMaterial で引く)
		uint8_t			subIdx = 0;				// サブセット番号
	};

	//=============================================================================
	// 描画用に引き終わったマテリアル(Model::RefMaterialRenderCache)
	//
	// テクスチャの SRV の番号まで引いた値。描くたびにテクスチャを引き直さないよう、
	// 描く側(DrawSubmitter)がモデルごとに作って覚えておく。
	// 個体ごとの色の倍率はここには入れない(インスタンスデータ側で掛ける)
	//=============================================================================
	struct ResolvedMaterial
	{
		Math::Color		baseColor = { 1.0f, 1.0f, 1.0f, 1.0f };
		Math::Vector3	emissive = { 1.0f, 1.0f, 1.0f };
		float			metallic = 0.0f;
		float			roughness = 1.0f;
		std::array<int, StandardPBR::TEXTURE_COUNT> textureSRVIndices = { -1, -1, -1, -1 };	// 引けなければ -1(シェーダーは「テクスチャ無し」として扱う)
		EAlpha			alphaMode = EAlpha::Opaque;		// どのキューで描くか
		uint32_t		permutationFlags = 0;			// マテリアルから出る PSO の印
	};

	struct MaterialRenderCache
	{
		static constexpr uint32_t NOT_BUILT = std::numeric_limits<uint32_t>::max();

		std::vector<ResolvedMaterial> materials = {};	// マテリアルと同じ並び
		uint32_t builtMaterialRevision = NOT_BUILT;		// 作ったときのマテリアルの版(Model::GetMaterialRevision)
		bool isComplete = false;						// 指しているテクスチャが全部引けたか(偽なら届くまで毎フレーム作り直す)

		// このフレームに描画リストへ積んだ位置(同じフレームに何体描いても1回だけ積む)
		uint64_t pushedFrameSerial = std::numeric_limits<uint64_t>::max();
		uint32_t pushedOffset = 0;
	};

	//=============================================================================
	// 描画コマンドのキャッシュ(Model::RefDrawCommandCache)
	//
	// 積み込みのたびに引き直していた「モデルが同じなら毎回同じ答えになる値」を、
	// 描く側(DrawSubmitter)がモデルごとに作って覚えておく。
	// 1体ごとに積み込みで計算するのは、ワールド行列とインスタンスデータとアイテムだけになる。
	//
	// パスごとの値(PSO の番号・ソートキー)は、描く側のパスの組み直しで変わるので、
	// パスの一覧の版(CameraPipelineManager::GetGeometryPassVersion)も一緒に覚える
	//=============================================================================

	// 描画コマンド1つぶん(Model::GetDrawCommandVec と同じ並び)
	struct DrawCommandRenderCache
	{
		Math::Matrix	nodeMat = {};				// ノードの変換(モデルのローカル空間)
		const Mesh*		pMesh = nullptr;			// メッシュ(LOD の段を作るときに読む。版が同じ間だけ有効)

		// メッシュシェーダーが引く位置(インスタンスデータへそのまま写す)
		uint32_t meshletOffset = 0;
		uint32_t meshletCount = 0;
		uint32_t cullStart = 0;
		uint32_t vertexOffset = 0;
		uint32_t uviOffset = 0;
		uint32_t primitiveOffset = 0;

		uint32_t	permutationFlags = 0;			// PSO の印(静的・マテリアルから出るもの)
		bool		isTransparent = false;			// 半透明のキューで描くか
		bool		isValid = false;				// 描けるか(メッシュ・マテリアルが引けなければ偽)

		// 下の passes のうち、このコマンドのぶんの範囲
		uint32_t passBegin = 0;
		uint32_t passCount = 0;
	};

	// 描画コマンド1つ × モデルを受け取るパス1つぶん
	struct DrawPassRenderCache
	{
		uint64_t	sortKey = 0;			// ソートキー(半透明は深さ以外の欄だけ。深さは並べる直前に入る)
		uint16_t	psoID = 0;				// 張る PSO の番号
	};

	struct DrawCommandCache
	{
		static constexpr uint32_t NOT_BUILT = std::numeric_limits<uint32_t>::max();

		std::vector<DrawCommandRenderCache>	commands = {};
		std::vector<DrawPassRenderCache>	passes = {};

		// 作ったときの版 : どれかが変わったら作り直す
		uint32_t builtRevision = NOT_BUILT;					// Model::GetRevision
		uint32_t builtMaterialRevision = NOT_BUILT;			// Model::GetMaterialRevision
		uint64_t builtPassVersion = std::numeric_limits<uint64_t>::max();	// パスの一覧の版

		// PSO が全部そろったか(シェーダーの読み込み中は作れないことがある)。偽ならフレームごとに作り直す
		bool isComplete = false;
		uint64_t builtFrameSerial = std::numeric_limits<uint64_t>::max();	// 同じフレームに2回作らない
	};

	/// <summary>
	/// サブアセットの番号を名前から作る。同じ名前が続いたら「名前#2」のように数を足してから作る
	/// </summary>
	/// <remarks>並び順ではなく名前で作るので、書き出し直して並びが変わっても同じものを指せる。0 は「無し」に取ってある</remarks>
	/// <param name="a_kind">種別("Material" / "Animation")</param>
	/// <param name="a_names">名前の並び(空の名前は「#添え字」として扱う)</param>
	/// <returns>名前と同じ並びの番号</returns>
	std::vector<uint32_t> MakeSubAssetIDs(std::string_view a_kind, const std::vector<std::string>& a_names);

	// ボーンレイヤー1つ分の、ノード1つへの効き
	struct BoneWeight
	{
		uint16_t nodeIndex = 0;		// モデル内のノード番号(Node::boneIndex ではない)
		float weight = 1.0f;		// 0〜1
	};

	// ボーンレイヤー : アニメーションレイヤリングで、上に重ねるアニメーターを
	// どのノードへどれだけ効かせるかのマスク(上半身だけ別のアニメーション、など)。
	// 参照する側は名前のハッシュで引く(並びが変わっても壊れないように)
	struct BoneMask
	{
		std::string name;
		UINT nameHash = 0;
		std::vector<BoneWeight> bones;	// ノード番号の昇順。載っていないノードは重み0
	};

	/// ボーンレイヤーの保存・読込(.mdl の末尾)
	/// 読込時は名前のハッシュも作り直す
	void ArchiveBoneMasks(Persistence::Archive& a_ar, std::vector<BoneMask>& a_masks);

	//==========================================================================================
	// LOD の1段
	//
	// LOD0(このモデル自身)より粗いモデルと、そこへ切り替える大きさ。
	// どの段で描くかは増幅シェーダーがパスごとのカメラで決める(影のカスケードは光源のカメラ)。
	//
	// ・LOD モデルの描画コマンド(サブセット)は、LOD0 と同じ並びにそろえること。
	//   i 番目の描画コマンドは LOD0 の i 番目の代わりに描かれる。LOD 側に無い番号は、その段では描かない
	// ・ノードの変換は LOD0 のものを使う(LOD モデルは同じノード構成で書き出すこと)
	// ・LOD を持てるのは LOD0 だけ。LOD モデル自身の LOD は読まない
	// ・アニメーションするモデルには効かない(スキニングは LOD0 で回すため)
	//==========================================================================================
	struct ModelLodLevel
	{
		GUID modelGUID = {};		// この段で描くモデル
		float screenSize = 0.1f;	// 画面の高さに対する、モデルの直径の割合。これより小さく映るとこの段で描く
	};

	// LOD の段数の上限(LOD0 を含まない)
	constexpr size_t MAX_MODEL_LOD_LEVELS = 4;

	/// LOD の保存・読込(.mdl の末尾。ボーンレイヤーの後ろ)
	void ArchiveLodLevels(Persistence::Archive& a_ar, std::vector<ModelLodLevel>& a_levels);

	struct ModelAssetData
	{
		std::string name;

		// 名前から作った番号(ModelRuntimeData の materials / animations と同じ並び)。保存はこちらで指す。
		// 外から指すのはマテリアルとアニメーション(アニメーターのノード)だけなので、メッシュには持たせない
		std::vector<uint32_t> materialIDs;
		std::vector<uint32_t> animationIDs;

		std::vector<Node> originalNodes;

		std::vector<int> rootNodeIndices;
		std::vector<int> boneNodeIndices;
		std::vector<int> meshNodeIndices;
		std::vector<int> collisionMeshNodeIndices;
		std::vector<int> drawMeshNodeIndices;

		// アニメーション用のボーンレイヤー
		std::vector<BoneMask> boneMasks;

		// LODモデル : LODが0のモデルにのみぶら下げれるようにする。
		// 細かい順(LOD1, LOD2, ...)に並べる
		std::vector<ModelLodLevel> lodLevels;
	};

	class Model;

	//=============================================================================
	// モデルの中身
	//
	// メッシュ・マテリアル・アニメーションはモデルが値で持つ(リソースマネージャーには預けない)。
	// 外からは番号(ModelPartIndex.h)で指し、引くときはモデルの Get 系を通す。
	// テクスチャと LOD は別のデータなので、ハンドルで持つ
	//=============================================================================
	struct ModelRuntimeData
	{
		std::vector<Material>		materials;		// 取り込んだマテリアル
		std::vector<Mesh>			meshes;
		std::vector<AnimationData>	animations;

		std::vector<ModelDrawCommand> drawCommands;

		// LODモデル(lodLevels と同じ並び)。読めなかった段は無効なハンドルのまま
		std::vector<Handle<Model>> lodModels;

		// モデル全体を囲む球(モデルのローカル空間。描画ノードの変換を掛けたもの)。
		// LOD を選ぶときに、画面にどれだけの大きさで映るかを測るのに使う
		DirectX::BoundingSphere localBounds = {};
	};
	// モデルデータ
	class Model
	{
	public:

		Model() = default;
		Model(ModelAssetData&& a_asset, ModelRuntimeData&& a_runtimeData, std::optional<ModelOptionData>&& a_option = std::nullopt)
			: m_AssetData(std::move(a_asset)), m_runtimeData(std::move(a_runtimeData)), m_opData(std::move(a_option))
		{}
		~Model() = default;
		NON_COPYABLE_MOVABLE(Model);

		/// <summary>
		/// 解放 : 中身(メッシュの GPU 領域など)を返す。リソースマネージャーがモデルを捨てるときに呼ぶ
		/// </summary>
		void Release();

		//------------------------------------------------------------------------------
		// 中身 : 番号で引く(範囲外なら nullptr)。ポインタはその場で使い切り、持ち越さないこと
		//------------------------------------------------------------------------------

		/// <summary>
		/// メッシュを引く
		/// </summary>
		/// <param name="a_index">モデルの中の番号</param>
		/// <returns>メッシュ(無ければ nullptr)</returns>
		const Mesh* GetMesh(MeshIndex a_index) const;

		/// <summary>
		/// マテリアルを引く
		/// </summary>
		/// <param name="a_index">モデルの中の番号(描画コマンドの枠)</param>
		/// <returns>マテリアル(無ければ nullptr)</returns>
		const Material* GetMaterial(MaterialIndex a_index) const;

		/// <summary>
		/// マテリアルを編集用に引く。値を変えたら NotifyMaterialChanged を呼ぶこと
		/// </summary>
		/// <param name="a_index">モデルの中の番号</param>
		/// <returns>マテリアル(無ければ nullptr)</returns>
		Material* RefMaterial(MaterialIndex a_index);

		/// <summary>
		/// マテリアルの値を変えたことを知らせる(描画用に引き終わった値を作り直させる)
		/// </summary>
		void NotifyMaterialChanged() { ++m_materialRevision; }

		/// <summary>
		/// 書き出し用に中身を引く(ModelIO::Write が Archive に通すため。値は変えない)
		/// </summary>
		Mesh* RefMesh(MeshIndex a_index);
		AnimationData* RefAnimation(AnimationIndex a_index);

		/// <summary>
		/// アニメーションを引く
		/// </summary>
		/// <param name="a_index">モデルの中の番号</param>
		/// <returns>アニメーション(無ければ nullptr)</returns>
		const AnimationData* GetAnimation(AnimationIndex a_index) const;

		// 中身の数
		size_t GetMeshCount() const { return m_runtimeData.meshes.size(); }
		size_t GetMaterialCount() const { return m_runtimeData.materials.size(); }
		size_t GetAnimationCount() const { return m_runtimeData.animations.size(); }

		//------------------------------------------------------------------------------
		// 名前から作った番号(保存用)と、中の番号の行き来
		//------------------------------------------------------------------------------

		/// <summary>
		/// 名前から作った番号からアニメーションの中の番号を引く
		/// </summary>
		/// <param name="a_id">名前から作った番号(0 なら無し)</param>
		/// <returns>中の番号(無ければ無効)</returns>
		AnimationIndex FindAnimation(uint32_t a_id) const;

		/// <summary>
		/// アニメーションの中の番号から、名前から作った番号を引く
		/// </summary>
		/// <param name="a_index">中の番号</param>
		/// <returns>名前から作った番号(無ければ 0)</returns>
		uint32_t GetAnimationID(AnimationIndex a_index) const;

		/// <summary>
		/// アニメーションを末尾に足す(道具・エディターでクリップを足すとき用)
		/// </summary>
		/// <remarks>
		/// 番号はアニメーション名から作る(MakeSubAssetIDs と同じ規則)。同じ番号がすでにあれば足さない。
		/// 既存のアニメーションの番号と並びは変えないので、それを指すアニメーターはそのまま使える。
		/// 中身の数が変わるので版を上げる。残すには ModelIO::Write で書き出す
		/// </remarks>
		/// <param name="a_animation">足すアニメーション(名前は a_name で上書きする)</param>
		/// <param name="a_name">アニメーション名</param>
		/// <returns>足したアニメーションの名前から作った番号。足せなければ 0</returns>
		uint32_t AddAnimation(AnimationData&& a_animation, const std::string& a_name);

		//------------------------------------------------------------------------------
		// 版 : 長く番号を持つ側・描画用の値を覚えておく側が、作り直しが要るかを見る
		//------------------------------------------------------------------------------

		// 中身の数や並びが変わると上がる
		uint32_t GetRevision() const { return m_revision; }

		// マテリアルの値が変わると上がる(NotifyMaterialChanged)
		uint32_t GetMaterialRevision() const { return m_materialRevision; }

		/// <summary>
		/// 描画用に引き終わったマテリアル(描く側だけが読み書きする。メインスレッド専用)
		/// </summary>
		/// <remarks>モデルの値ではなく描く側の覚え書きなので、const のモデルからも書ける</remarks>
		MaterialRenderCache& RefMaterialRenderCache() const { return m_materialRenderCache; }

		/// <summary>
		/// 描画コマンドのキャッシュ(描く側だけが読み書きする。メインスレッド専用)
		/// </summary>
		/// <remarks>モデルの値ではなく描く側の覚え書きなので、const のモデルからも書ける</remarks>
		DrawCommandCache& RefDrawCommandCache() const { return m_drawCommandCache; }

		// ---- アクセサ ----
		const std::vector<uint32_t>&				GetMaterialIDs()		const { return m_AssetData.materialIDs; }
		const std::vector<uint32_t>&				GetAnimationIDs()		const { return m_AssetData.animationIDs; }

		// モデルが管理する実データ
		const std::string& GetName() const { return m_AssetData.name; }
		const std::vector<Node>& GetOriginalNodeVec() const { return m_AssetData.originalNodes; }

		// 各種インデックス配列
		const std::vector<int>& GetRootNodeVec() const { return m_AssetData.rootNodeIndices; }
		const std::vector<int>& GetBoneNodeVec() const { return m_AssetData.boneNodeIndices; }
		const std::vector<int>& GetMeshNodeVec() const { return m_AssetData.meshNodeIndices; }
		const std::vector<int>& GetCollisionMeshNodeVec() const { return m_AssetData.collisionMeshNodeIndices; }
		const std::vector<int>& GetDrawNodeVec() const { return m_AssetData.drawMeshNodeIndices; }

		// アニメーション用のボーンレイヤー
		const std::vector<BoneMask>& GetBoneMaskVec() const { return m_AssetData.boneMasks; }
		std::vector<BoneMask>& RefBoneMaskVec() { return m_AssetData.boneMasks; }		// エディターでの編集用

		// 名前のハッシュからボーンレイヤーを引く。無ければ nullptr
		const BoneMask* FindBoneMask(UINT a_nameHash) const;

		// 描画時用コマンド取得
		const std::vector<ModelDrawCommand>& GetDrawCommandVec() const { return m_runtimeData.drawCommands; }

		// LOD
		const std::vector<ModelLodLevel>& GetLodLevelVec() const { return m_AssetData.lodLevels; }
		std::vector<ModelLodLevel>& RefLodLevelVec() { return m_AssetData.lodLevels; }		// エディターでの編集用
		const std::vector<Handle<Model>>& GetLodModels() const { return m_runtimeData.lodModels; }
		void SetLodModels(std::vector<Handle<Model>>&& a_lodModels) { m_runtimeData.lodModels = std::move(a_lodModels); }		// エディターでの編集用

		// モデル全体を囲む球(ローカル空間)
		const DirectX::BoundingSphere& GetLocalBounds() const { return m_runtimeData.localBounds; }

		// 追加設定
		const std::optional<ModelOptionData>& GetOptionData() const { return m_opData; }
		std::optional<ModelOptionData>& RefOptionData() { return m_opData; }		// エディターでの編集用

		// モデルの全データ取得
		const ModelAssetData& GetAssestData() const { return m_AssetData; }
		const ModelRuntimeData& GetRuntimeData() const { return m_runtimeData; }

	private:

		// アセットデータ
		ModelAssetData m_AssetData = {};

		// ランタイムデータ
		ModelRuntimeData m_runtimeData = {};

		// 追加設定
		std::optional<ModelOptionData> m_opData = {};

		// 描画命令キャッシュ
		mutable DrawCommandCache m_drawCommandCache = {};

		// 版(GetRevision / GetMaterialRevision)
		uint32_t m_revision = 0;
		uint32_t m_materialRevision = 0;

		// 描画用に引き終わったマテリアル(描く側の覚え書き)
		mutable MaterialRenderCache m_materialRenderCache = {};
	};
}
