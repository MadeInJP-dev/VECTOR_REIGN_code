#pragma once

#include "../Material/Material.h"
#include "../Animation/Animation.h"
#include "../Mesh/Mesh.h"
#include "../Node/Node.h"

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
		uint16_t nodeIndex;						// モデル内のローカルノード番号
		Handle<Mesh> meshHandle;				// 描画するメッシュ
		uint16_t materialSlot;					// マテリアルの枠(モデルのマテリアルの並び)。実体は Model::ResolveMaterial で引く
		uint8_t  subIdx;						// サブセット番号
	};

	//=============================================================================
	// マテリアルの差し替え
	//
	// 枠はモデルの中のマテリアルの番号(名前から作る。ModelAssetData::materialIDs)で指す。
	// 解決の順 : エンティティの差し替え → モデルの既定(materialDefaults)→ 取り込んだマテリアル
	//=============================================================================
	// エンティティから渡す差し替え1つ
	struct MaterialSlotOverride
	{
		uint32_t			slotID = 0;		// 枠(モデルの中のマテリアルの番号)
		Handle<Material>	handle = {};	// 差し替えるマテリアル
	};

	// モデルの既定の差し替え1つ(モデルのファイルに保存する)
	struct ModelMaterialDefault
	{
		uint32_t	slotID = 0;				// 枠
		Core::GUID	materialGUID = {};		// 差し替えるマテリアルアセット
	};

	/// 既定の差し替えの保存・読込(.mdl の末尾。追加設定の後ろ)
	void ArchiveMaterialDefaults(Persistence::Archive& a_ar, std::vector<ModelMaterialDefault>& a_defaults);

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

		// サブアセットの番号(ModelRuntimeData の materials / animations と同じ並び)。
		// 外から指すのはマテリアル(差し替えの枠)とアニメーション(アニメーターのノード)だけなので、メッシュには持たせない
		std::vector<uint32_t> materialIDs;
		std::vector<uint32_t> animationIDs;

		// マテリアルの既定の差し替え
		std::vector<ModelMaterialDefault> materialDefaults;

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

	struct ModelRuntimeData
	{
		std::vector<Handle<Material>> materials;			// 取り込んだマテリアル(モデルの中)
		std::vector<Handle<Material>> slotMaterials;		// 枠ごとに使うマテリアル(既定の差し替えを当てたもの。materials と同じ並び)
		std::vector<Handle<Mesh>> meshes;
		std::vector<Handle<AnimationData>> animations;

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

		// 解放
		void Release();


		/// <summary>
		/// アニメーションのハンドルから番号を引く
		/// </summary>
		/// <param name="a_handle">アニメーションのハンドル</param>
		/// <returns>番号(無ければ 0)</returns>
		uint32_t GetAnimationIDFromHandle(const Handle<AnimationData>& a_handle) const;

		/// <summary>
		/// 番号からアニメーションのハンドルを引く
		/// </summary>
		/// <param name="a_id">番号</param>
		/// <returns>ハンドル(無ければ無効)</returns>
		Handle<AnimationData> GetAnimationHandleFromID(uint32_t a_id) const;

		/// <summary>
		/// 枠に使うマテリアルを引く(エンティティの差し替え → モデルの既定 → 取り込んだもの)
		/// </summary>
		/// <param name="a_slot">枠(描画コマンドの materialSlot)</param>
		/// <param name="a_overrides">エンティティの差し替え(無ければ空)</param>
		/// <returns>マテリアルのハンドル(枠が無ければ無効)</returns>
		Handle<Material> ResolveMaterial(uint16_t a_slot, std::span<const MaterialSlotOverride> a_overrides = {}) const;

		/// <summary>
		/// 番号から枠を引く
		/// </summary>
		/// <param name="a_slotID">枠の番号</param>
		/// <returns>枠(materials の添え字)。無ければ -1</returns>
		int FindMaterialSlot(uint32_t a_slotID) const;

		/// <summary>
		/// 既定の差し替えを当て直す(エディターで既定を変えたとき)
		/// </summary>
		/// <param name="a_slot">枠</param>
		/// <param name="a_handle">使うマテリアル(無効なら取り込んだものに戻す)</param>
		void SetSlotMaterial(uint16_t a_slot, const Handle<Material>& a_handle);

		// ---- アクセサ ----
		// データのハンドル
		const std::vector<Handle<Material>>&		GetMaterialHandles()	const { return m_runtimeData.materials; }		// 取り込んだマテリアル
		const std::vector<uint32_t>&				GetMaterialIDs()		const { return m_AssetData.materialIDs; }
		const std::vector<uint32_t>&				GetAnimationIDs()		const { return m_AssetData.animationIDs; }
		const std::vector<ModelMaterialDefault>&	GetMaterialDefaults()	const { return m_AssetData.materialDefaults; }
		std::vector<ModelMaterialDefault>&			RefMaterialDefaults()		{ return m_AssetData.materialDefaults; }		// エディターでの編集用
		const std::vector<Handle<Mesh>>&			GetMeshHandles()		const { return m_runtimeData.meshes; }
		const std::vector<Handle<AnimationData>>&	GetAnimationHandles()	const { return m_runtimeData.animations; }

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
	};
}
