#include "Engine/Graphics/Frame/DrawSubmitter/DrawSubmitter.h"

#include "Engine/Graphics/GraphicsEngine.h"
#include "Engine/Graphics/Device/RenderDevice.h"
#include "Engine/Graphics/Frame/MeshBufferAllocator/MeshBufferAllocator.h"
#include "Engine/Graphics/PipelineState/PipelineStateManager/PipelineStateManager.h"
#include "Engine/Graphics/RenderingPipeline/CameraPipelineManager/CameraPipelineManager.h"
#include "Engine/Graphics/RenderingPipeline/Core/Pass/Pass.h"

#include "Engine/Resource/Manager/ResourceManager/ResourceManager.h"
#include "Engine/ECS/World/World.h"
#include "Engine/Graphics/Frame/DrawList/UIData.h"

namespace Engine::Graphics
{
	namespace
	{
		// ソートキーの欄(14bit)へ入れる値 : モデルの番号と、モデルの中の番号を混ぜる。
		// 並べ替えとまとめのためだけの値で、ここから実体は引かない(溢れて被っても並びが少し甘くなるだけ)
		uint64_t MakeSortID(const Handle<Resource::Model>& a_modelHandle, uint16_t a_localIndex)
		{
			constexpr uint64_t SORT_ID_MASK = (1ull << 14) - 1;
			return ((static_cast<uint64_t>(a_modelHandle.GetIndex()) << 4) ^ a_localIndex) & SORT_ID_MASK;
		}
	}

	void DrawSubmitter::Init(GraphicsEngine* a_pGraphicsEngine)
	{
		// 積み込みは1フレームに何万回も通るので、引く先はここで控えておく。
		// どれも GraphicsEngine の持ち物で、このクラスより長生きする
		m_pDrawLists = a_pGraphicsEngine->RefDrawLists();
		m_pResourceManager = a_pGraphicsEngine->RefResourceManager();
		m_pPipelineStateManager = a_pGraphicsEngine->RefPipelineStateManager();
		m_pMeshBufferAllocator = a_pGraphicsEngine->RefMeshBufferAllocator();
		m_pCameraPipelines = a_pGraphicsEngine->RefCameraPipelines();
		m_pRenderDevice = a_pGraphicsEngine->RefRenderDevice();
		m_renderWidth = a_pGraphicsEngine->GetRenderWidth();
		m_renderHeight = a_pGraphicsEngine->GetRenderHeight();
	}

	void DrawSubmitter::SubmitSkinning(const GPUSkiningSubmitDesc& a_desc)
	{
		if (!a_desc.pWorld) return;
		auto& _world = *a_desc.pWorld;

		const auto* _pModel = (*m_pResourceManager).Get(a_desc.modelHandle);
		if (!_pModel) return;

		// このワールドのボーン行列をパレットへ積み、GPU上の土台を得る
		const uint32_t _boneBaseIndex = m_pDrawLists->AcquireBoneBaseIndex(_world);

		const auto& _drawCmdVec = _pModel->GetDrawCommandVec();
		for (const auto& _cmd : _drawCmdVec)
		{
			// メッシュ取得
			const auto* _pMesh = _pModel->GetMesh(_cmd.meshIndex);
			if (!_pMesh) continue;

			// レイトレ用データを持たないメッシュはスキニング登録できない
			if (!_pMesh->HasRtData()) continue;

			SkinningDispatchItem _item = {};
			_item.pWorld = &_world;
			_item.staticVertexHandle = _pMesh->GetRtData().vertexHandle;
			_item.skinVertexHandle = _pMesh->GetRtData().skinVertexHandle;
			_item.staticIndexHandle = _pMesh->GetRtData().indexHandle;
			_item.nodePoseMat = a_desc.nodeposeHandle;
			_item.animHandle = a_desc.rtAnimHandle;
			_item.boneHandle = a_desc.boneHandle;

			// スキニングのコンピュートが読むのはGPU上の位置なので土台を足す
			_item.boneBufferStart = _boneBaseIndex + a_desc.boneHandle.startIndex;

			auto& _pool = _world.RefResource<Pool::ItemPool<Raytracing::DynamicRaytracingData>>();
			auto* _data = _pool.Get(a_desc.rtAnimHandle);
			if (!_data) continue;

			for (auto& _meshData : _data->meshDataVec)
			{
				if (_cmd.meshIndex == _meshData.meshIndex)
				{
					_item.animatedHandle = _meshData.animatedVertexHandle;
				}
			}

			m_pDrawLists->AddSkinning(_item);
		}
	}

	void DrawSubmitter::SubmitModel(const ModelSubmitDesc& a_desc)
	{
		// 計測(有効なときだけ) : 区間の境目で LapTiming を呼び、前の境目からの時間をその区間へ足す
		uint64_t _tick = BeginTiming();
		if (m_isTiming) m_timing.modelCount++;

		const auto* _pModel = (*m_pResourceManager).Get(a_desc.modelHandle);
		if (!_pModel) return;

		// 過去行列が無ければ止まっているものとして今の行列を使う
		const Math::Matrix& _prevWorldMat = a_desc.prevWorldMat ? *a_desc.prevWorldMat : a_desc.worldMat;

		// LOD : モデル全体を囲む球をワールドへ移しておく。
		// どのサブセットも同じ球で段を選ぶので、1体の中で段が食い違わない
		const bool _hasLod = !_pModel->GetLodModels().empty();
		Math::Vector4 _worldSphere = {};
		if (_hasLod)
		{
			DirectX::BoundingSphere _sphere = {};
			_pModel->GetLocalBounds().Transform(_sphere, Math::DX::Load(a_desc.worldMat));
			_worldSphere = Math::Vector4(_sphere.Center.x, _sphere.Center.y, _sphere.Center.z, _sphere.Radius);
		}

		LapTiming(ESubmitSection::ModelLookup, _tick);

		// 描画コマンドのキャッシュ(マテリアルも含む)を用意し、マテリアルをこのフレームに1回だけ写す
		Resource::DrawCommandCache& _cache = PrepareDrawCommandCache(*_pModel, a_desc.modelHandle);
		LapTiming(ESubmitSection::FetchResources, _tick);
		const uint32_t _materialOffset = PushModelMaterials(_cache);
		LapTiming(ESubmitSection::Material, _tick);

		// フェード中(ディザーで抜く)は PSO が変わるので、覚えた値を使わずに毎回引く
		const Math::Vector4* _pWorldSphere = _hasLod ? &_worldSphere : nullptr;
		if (a_desc.fade >= 1.0f)
		{
			SubmitCachedModel(a_desc, *_pModel, _cache, _prevWorldMat, _pWorldSphere, _materialOffset, _tick);
		}
		else
		{
			SubmitFadingModel(a_desc, *_pModel, _prevWorldMat, _pWorldSphere, _materialOffset, _tick);
		}
	}

	//======================================================================================
	// 描画コマンドのキャッシュを読む経路(ふつうはこちら)
	//
	// メッシュレットの位置・ノードの行列・PSO・ソートキーはモデルが覚えている(PrepareDrawCommandCache)。
	// ここで1体ごとに作るのは、ワールド行列・インスタンスデータ・描画アイテムだけ。
	// フェード中(ディザーで抜く)は PSO が変わるので、下の毎回引く経路で積む
	//======================================================================================
	void DrawSubmitter::SubmitCachedModel(
		const ModelSubmitDesc& a_desc,
		const Resource::Model& a_model,
		const Resource::DrawCommandCache& a_cache,
		const Math::Matrix& a_prevWorldMat,
		const Math::Vector4* a_pWorldSphere,
		uint32_t a_materialOffset,
		uint64_t& a_refTick)
	{
		// モデルが持っている描画コマンド（サブセット）
		const auto& _drawCmdVec = a_model.GetDrawCommandVec();

		const size_t _cmdNum = (std::min)(_drawCmdVec.size(), a_cache.commands.size());
		for (size_t _cmdIndex = 0; _cmdIndex < _cmdNum; ++_cmdIndex)
		{
			const auto& _cmd = _drawCmdVec[_cmdIndex];
			const Resource::DrawCommandRenderCache& _cmdCache = a_cache.commands[_cmdIndex];
			if (!_cmdCache.isValid || _cmdCache.passCount == 0) continue;

			// 行列と LOD の段
			const Math::Matrix _mat = _cmdCache.nodeMat * a_desc.worldMat;
			const Math::Matrix _prevMat = _cmdCache.nodeMat * a_prevWorldMat;

			uint32_t _lodStart = 0;
			uint32_t _lodCount = 0;
			if (a_pWorldSphere)
			{
				PushMeshLodData(a_model, _cmdIndex, _cmd, _cmdCache.pMesh, *a_pWorldSphere, _lodStart, _lodCount);
			}
			LapTiming(ESubmitSection::Transform, a_refTick);

			// インスタンスデータ : パスをまたいで1つを共有する
			MeshInstanceData _instance = {};
			_instance.worldMat = _mat.Transpose();
			_instance.prevWorldMat = _prevMat.Transpose();
			_instance.materialOffset = a_materialOffset + _cmd.materialIndex.value;
			_instance.meshletOffset = _cmdCache.meshletOffset;
			_instance.vertexOffset = _cmdCache.vertexOffset;
			_instance.uviOffset = _cmdCache.uviOffset;
			_instance.primitiveOffset = _cmdCache.primitiveOffset;
			_instance.cullStart = _cmdCache.cullStart;
			_instance.meshletCount = _cmdCache.meshletCount;
			_instance.animatedVertexStart = 0;
			_instance.isAnimated = 0;
			_instance.lodStart = _lodStart;
			_instance.lodCount = _lodCount;
			_instance.fade = 1.0f;
			_instance.colorScale = a_desc.colorScale;
			_instance.emissiveScale = a_desc.emissiveScale;
			_instance.emissiveAdd = a_desc.bloomAdd;
			const UINT _instanceIndex = m_pDrawLists->AddInstanceData(_instance);
			LapTiming(ESubmitSection::InstanceData, a_refTick);

			// 描画アイテム : パスの数だけ。PSO とソートキーは覚えたものを写す
			for (uint32_t _passNo = 0; _passNo < _cmdCache.passCount; ++_passNo)
			{
				const Resource::DrawPassRenderCache& _passCache = a_cache.passes[_cmdCache.passBegin + _passNo];

				LightWeightDrawItem _item = {};
				_item.sortKey.value = _passCache.sortKey;
				_item.subIndex = _cmd.subIdx;
				_item.modelHandle = a_desc.modelHandle;
				_item.meshIndex = _cmd.meshIndex;
				_item.isAnimation = false;
				_item.meshInstanceIndex = _instanceIndex;
				_item.subsetMeshletCount = _cmdCache.meshletCount;
				_item.psoID = _passCache.psoID;
				if (_cmdCache.isTransparent)
				{
					// 深さはカメラが確定してから(SortTransparentItems)決めるので、位置だけ控える
					_item.isTransparent = true;
					_item.sortPos = { _mat._41, _mat._42, _mat._43 };
				}
				m_pDrawLists->AddItem(_item);
			}
			if (m_isTiming) m_timing.itemCount += _cmdCache.passCount;
			LapTiming(ESubmitSection::AddItem, a_refTick);
		}
	}

	// 毎回引く経路(フェード中) : マテリアルから PSO の印を組み、パスごとに積む
	void DrawSubmitter::SubmitFadingModel(
		const ModelSubmitDesc& a_desc,
		const Resource::Model& a_model,
		const Math::Matrix& a_prevWorldMat,
		const Math::Vector4* a_pWorldSphere,
		uint32_t a_materialOffset,
		uint64_t& a_refTick)
	{
		const auto& _drawCmdVec = a_model.GetDrawCommandVec();
		for (size_t _cmdIndex = 0; _cmdIndex < _drawCmdVec.size(); ++_cmdIndex)
		{
			const auto& _cmd = _drawCmdVec[_cmdIndex];

			// -----------------------------------------------------
			// リソースの取得と検証
			// -----------------------------------------------------
			const Resource::Mesh* _pMesh = nullptr;
			const Resource::Material* _pMaterial = nullptr;
			const bool _isFetched = FetchDrawResources(a_model, _cmd, _pMesh, _pMaterial);
			LapTiming(ESubmitSection::FetchResources, a_refTick);
			if (!_isFetched) continue;

			// -----------------------------------------------------
			// 行列計算
			// -----------------------------------------------------
			Math::Matrix _nodeTransMat(a_model.GetOriginalNodeVec()[_cmd.nodeIndex].worldTransform);
			Math::Matrix _mat = _nodeTransMat * a_desc.worldMat;
			Math::Matrix _prevMat = _nodeTransMat * a_prevWorldMat;

			// -----------------------------------------------------
			// PermutationFlags の構築
			// -----------------------------------------------------
			// この経路は静的モデル専用(アニメーションするモデルはボーンを受け取る方の SubmitModel)
			constexpr bool IS_ANIMATION = false;
			uint32_t _flags = static_cast<uint32_t>(Engine::Graphics::EShaderPermutationFlags::None);
			_flags |= static_cast<uint32_t>(Engine::Graphics::EShaderPermutationFlags::Static);

			// マテリアルから出る印(アルファで抜くか など)
			_flags |= _pMaterial->GetRenderData().permutationFlags;

			Engine::Graphics::PSOKey _psoKey = {};
			_psoKey.permutationFlags = _flags;

			// -----------------------------------------------------
			// LOD の段 : どの段で描くかは増幅シェーダーがパスごとに決める
			// -----------------------------------------------------
			uint32_t _lodStart = 0;
			uint32_t _lodCount = 0;
			if (a_pWorldSphere)
			{
				PushMeshLodData(a_model, _cmdIndex, _cmd, _pMesh, *a_pWorldSphere, _lodStart, _lodCount);
			}

			// -----------------------------------------------------
			// 各パスへの描画アイテム登録(共通処理)。中の区間はあちらで数える
			// -----------------------------------------------------
			RegisterDrawCommandToPasses(
				a_desc.modelHandle, _cmd, _pMesh, *_pMaterial, a_materialOffset,
				_mat, _prevMat,
				IS_ANIMATION, 0 /*animatedVertexStart*/,
				a_desc.colorScale, a_desc.emissiveScale, a_desc.bloomAdd, _psoKey,
				_lodStart, _lodCount, a_desc.fade);
			a_refTick = BeginTiming();
		}
	}

	void DrawSubmitter::SubmitModel(const AnimationModelSubmitDesc& a_desc)
	{
		if (!a_desc.pWorld) return;
		auto& _world = *a_desc.pWorld;

		const auto* _pModel = (*m_pResourceManager).Get(a_desc.modelHandle);
		if (!_pModel) return;

		// 過去行列が無ければ止まっているものとして今の行列を使う
		const Math::Matrix& _prevWorldMat = a_desc.prevWorldMat ? *a_desc.prevWorldMat : a_desc.worldMat;

		// ノード行列取得
		auto& _nodePosePool = _world.RefResource<Pool::RangePool<Resource::NodePoseMatrix>>();
		const auto& _nodePoseMatVec = _nodePosePool.GetRange(a_desc.nodeposeHandle);

		// アニメーション後データ (※1つのモデルに対して共通ならループ外で取得・チェックすると効率的です)
		auto& _pool = _world.RefResource<Pool::ItemPool<Raytracing::DynamicRaytracingData>>();
		auto* _data = _pool.Get(a_desc.rtAnimHandle);
		if (!_data) return;

		// このワールドのボーン行列をパレットへ積む。
		// 戻り値の土台位置はここでは使わない(頂点をスキニングするのはコンピュートの
		// スキニングパスで、描画側はその結果の頂点バッファを読むだけ)。
		// ただし積むこと自体はそのパスに要るので、呼び出しを外してはいけない
		m_pDrawLists->AcquireBoneBaseIndex(_world);

		// マテリアル : 描画コマンドのキャッシュが持つ値を、このフレームに1回だけ写す
		Resource::DrawCommandCache& _cache = PrepareDrawCommandCache(*_pModel, a_desc.modelHandle);
		const uint32_t _materialOffset = PushModelMaterials(_cache);

		// モデルが持っている描画コマンド（サブセット）を展開
		const auto& _drawCmdVec = _pModel->GetDrawCommandVec();
		for (const auto& _cmd : _drawCmdVec)
		{
			// メッシュ・マテリアルの取得と検証
			const Resource::Mesh* _pMesh = nullptr;
			const Resource::Material* _pMaterial = nullptr;
			if (!FetchDrawResources(*_pModel, _cmd, _pMesh, _pMaterial)) continue;

			// -----------------------------------------------------
			// アニメーション用頂点オフセットの検索
			// -----------------------------------------------------
			uint32_t _animatedVertexStart = 0;
			if (_data)
			{
				for (const auto& _meshData : _data->meshDataVec)
				{
					if (_cmd.meshIndex == _meshData.meshIndex)
					{
						_animatedVertexStart = _meshData.animatedVertexHandle.startIndex;
						break; // 見つかったらループを抜ける
					}
				}
			}

			// ノードのワールド行列を確定
			// モデル差し替え直後などで描画コマンドとポーズ領域のサイズが食い違った場合は
			// クラッシュさせずこのコマンドの描画をスキップする
			if (_cmd.nodeIndex >= _nodePoseMatVec.size()) continue;
			Math::Matrix _nodeTransMat(_nodePoseMatVec[_cmd.nodeIndex].world);
			Math::Matrix _mat = _nodeTransMat * a_desc.worldMat;

			Math::Matrix _prevMat = _nodeTransMat * _prevWorldMat;

			// =========================================================
			// PermutationFlags を構築
			// =========================================================
			uint32_t _flags = static_cast<uint32_t>(Engine::Graphics::EShaderPermutationFlags::None);

			// アニメーション判定
			bool _isAnimation = (a_desc.boneHandle.count > 0);
			_flags |= static_cast<uint32_t>(_isAnimation ?
				Engine::Graphics::EShaderPermutationFlags::Skinned :
				Engine::Graphics::EShaderPermutationFlags::Static);

			// マテリアルから出る印(アルファで抜くか など)
			_flags |= _pMaterial->GetRenderData().permutationFlags;

			// PSOKey作成
			Engine::Graphics::PSOKey _psoKey = {};
			_psoKey.permutationFlags = _flags;

			// =========================================================
			// 各パスへ描画アイテムを投げる(共通処理)
			// =========================================================
			RegisterDrawCommandToPasses(
				a_desc.modelHandle, _cmd, _pMesh, *_pMaterial, _materialOffset,
				_mat, _prevMat,
				_isAnimation, _animatedVertexStart,
				a_desc.colorScale, a_desc.emissiveScale, a_desc.bloomAdd, _psoKey,
				0 /*lodStart*/, 0 /*lodCount*/, a_desc.fade);
		}
	}

	void DrawSubmitter::SubmitGroundModel(const GroundModelSubmitDesc& a_desc)
	{
		const auto* _pModel = (*m_pResourceManager).Get(a_desc.modelHandle);
		if (!_pModel) return;

		// マテリアル : 描画コマンドのキャッシュが持つ値を、このフレームに1回だけ写す
		Resource::DrawCommandCache& _cache = PrepareDrawCommandCache(*_pModel, a_desc.modelHandle);
		const uint32_t _materialOffset = PushModelMaterials(_cache);

		// モデルが持っている描画コマンド（サブセット）を展開
		const auto& _drawCmdVec = _pModel->GetDrawCommandVec();

		for (const auto& _cmd : _drawCmdVec)
		{
			// -----------------------------------------------------
			// リソースの取得と検証
			// -----------------------------------------------------
			const Resource::Mesh* _pMesh = nullptr;
			const Resource::Material* _pMaterial = nullptr;
			if (!FetchDrawResources(*_pModel, _cmd, _pMesh, _pMaterial)) continue;

			// -----------------------------------------------------
			// 行列計算
			// -----------------------------------------------------
			Math::Matrix _nodeTransMat(_pModel->GetOriginalNodeVec()[_cmd.nodeIndex].worldTransform);
			Math::Matrix _mat = _nodeTransMat * a_desc.worldMat;
			Math::Matrix _prevMat = _nodeTransMat * a_desc.worldMat;		// 動くことはない予定

			// -----------------------------------------------------
			// PermutationFlags の構築
			// -----------------------------------------------------
			// この経路は静的モデル専用(アニメーションするモデルはボーンを受け取る方の SubmitModel)
			constexpr bool IS_ANIMATION = false;
			uint32_t _flags = static_cast<uint32_t>(Engine::Graphics::EShaderPermutationFlags::None);
			_flags |= static_cast<uint32_t>(Engine::Graphics::EShaderPermutationFlags::Static);

			// マテリアルから出る印(アルファで抜くか など)
			_flags |= _pMaterial->GetRenderData().permutationFlags;

			Engine::Graphics::PSOKey _psoKey = {};
			_psoKey.permutationFlags = _flags;

			// -----------------------------------------------------
			// 各パスへの描画アイテム登録(共通処理)
			// -----------------------------------------------------
			RegisterDrawCommandToPasses(
				EGeometryQueue::Ground,
				a_desc.modelHandle, _cmd, _pMesh, *_pMaterial, _materialOffset,
				_mat, _prevMat,
				IS_ANIMATION, 0 /*animatedVertexStart*/,
				{}, {}, {}, _psoKey);
		}
	}

	//------------------------------------------------------------------------------------------
	// 境界面を1枚積む
	//
	// モデルと違ってパスごとのPSOも描画アイテムも作らない。
	// 描くパスは BoundaryPass だけなので、面の情報をそのまま積んでおき、
	// パスが1枚ずつ定数バッファへ詰めて描く
	//------------------------------------------------------------------------------------------
	void DrawSubmitter::SubmitBoundary(const BoundarySubmitDesc& a_desc)
	{
		// 画像が読めていなければ、そのフレームは描かない(白い板が出ないように)
		const int _texIndex = GetSRVIndexFromTextureHandle(a_desc.texHandle);
		if (_texIndex < 0) return;

		BoundaryDrawData _data = {};
		_data.worldMat = a_desc.worldMat;
		_data.color = Math::DX::ToVector4(a_desc.color);
		_data.revealPos = a_desc.revealPos;
		_data.revealStartDistance = a_desc.revealStartDistance;
		_data.revealEndDistance = a_desc.revealEndDistance;
		_data.uvTiling = a_desc.uvTiling;
		_data.uvScroll = a_desc.uvScroll;
		_data.texIndex = static_cast<UINT>(_texIndex);
		_data.time = a_desc.time;
		_data.scanLineDensity = a_desc.scanLineDensity;
		_data.opacityScanLine = a_desc.opacityScanLine;
		_data.opacityNoise = a_desc.opacityNoise;
		_data.flickeringSpeed = a_desc.flickeringSpeed;
		_data.flickeringStrength = a_desc.flickeringStrength;

		m_pDrawLists->AddBoundary(_data);
	}

	//------------------------------------------------------------------------------------------
	// トレイルの帯を1本積む
	//
	// 境界面と同じく描くパスが1つ(TransparentPass)なので、パスごとのPSOもアイテムも作らない。
	// 絵が読み込み中なら色だけで描く(帯ごと消すと、出始めの軌跡が欠ける)
	//------------------------------------------------------------------------------------------
	void DrawSubmitter::SubmitTrail(
		std::span<const TrailVertex> a_vertices,
		const Handle<Resource::Texture>& a_texHandle,
		bool a_isAdditive,
		const Math::Vector3& a_sortPos)
	{
		TrailDrawItem _item = {};
		const int _texIndex = a_texHandle.IsValid() ? GetSRVIndexFromTextureHandle(a_texHandle) : -1;
		_item.textureIndex = (_texIndex >= 0) ? static_cast<UINT>(_texIndex) : 0xFFFFFFFFu;
		_item.isAdditive = a_isAdditive ? 1u : 0u;
		_item.sortPos = a_sortPos;

		m_pDrawLists->AddTrail(a_vertices, _item);
	}

	//------------------------------------------------------------------------------------------
	// アニメーションするモデルの BLAS と頂点領域を用意する
	//
	// 要求はワールドごとに積まれる(AnimationModelStartSystem など)ので、ワールドを受け取る。
	// 一番上のワールドだけを見ると、下に重なったシーンやエフェクトエディターのワールドの要求を取りこぼす。
	//
	// コマンドは専用のリストに積んで先に提出する。
	// 提出した順に流れるので、同じフレームの Execute(スキニング・BLAS更新)より前に構築される
	//------------------------------------------------------------------------------------------
	void DrawSubmitter::ProcessDynamicRaytracingInit(ECS::World& a_world)
	{
		// 必須リソースの存在チェック
		if (!a_world.HasResource<Pool::ItemPool<Raytracing::DynamicRaytracingData>>()) return;
		if (!a_world.HasResource<std::vector<Engine::Graphics::Raytracing::DynamicRaytracingInitRequest>>()) return;

		auto& _initRequestVec = a_world.RefResource<std::vector<Engine::Graphics::Raytracing::DynamicRaytracingInitRequest>>();
		if (_initRequestVec.empty()) return;

		auto& _dynamicPool = a_world.RefResource<Pool::ItemPool<Raytracing::DynamicRaytracingData>>();

		auto* _pDevice = m_pRenderDevice->RefDevice();
		auto* _pCmdList = m_pRenderDevice->AcquireDirectCommandList();

		// モデルのリソースからBLASと頂点バッファをコピー
		for (auto& _initReq : _initRequestVec)
		{
			// ターゲットとなるインスタンスデータと、ソースとなるモデルデータの取得
			auto* _pData = _dynamicPool.Ref(_initReq.dynamicInstanceHandle);
			auto* _pModel = (*m_pResourceManager).Get(_initReq.modelHandle);
			if (!_pData || !_pModel) continue;

			// モデル内の各メッシュごとに動的BLASを構築
			for (size_t _meshNo = 0; _meshNo < _pModel->GetMeshCount(); ++_meshNo)
			{
				// メッシュの有効性チェック
				const Resource::MeshIndex _meshIndex(static_cast<uint16_t>(_meshNo));
				const auto* _pMesh = _pModel->GetMesh(_meshIndex);
				if (!_pMesh || !_pMesh->HasRtData()) continue;

				// メッシュデータの追加と参照の取得
				_pData->meshDataVec.emplace_back();
				auto& _targetMeshData = _pData->meshDataVec.back();

				// インスタンス専用のアニメーション用頂点バッファ領域をメガバッファから割り当て
				UINT _vertexCount = _pMesh->GetRtData().vertexHandle.count;
				_targetMeshData.animatedVertexHandle = m_pMeshBufferAllocator->AllocateAnimatedVertex(_vertexCount);

				// サブメッシュ（マテリアル単位）ごとのジオメトリ情報を構築
				std::vector<D3D12_RAYTRACING_GEOMETRY_DESC> _descVec = {};
				_descVec.reserve(_pMesh->GetMetaData().subsets.size());

				// レイトレーシング用データ作成
				for (auto& _subset : _pMesh->GetMetaData().subsets)
				{
					// ジオメトリ記述作成
					D3D12_RAYTRACING_GEOMETRY_DESC _desc = {};
					_desc.Type = D3D12_RAYTRACING_GEOMETRY_TYPE_TRIANGLES;
					_desc.Flags = D3D12_RAYTRACING_GEOMETRY_FLAG_OPAQUE;
					// 頂点バッファ
					_desc.Triangles.VertexBuffer.StartAddress =
						m_pMeshBufferAllocator->GetAnimatedVertexBuffer().GetGPUVirtualAddress() +
						(_targetMeshData.animatedVertexHandle.startIndex * sizeof(Resource::AnimatedVertex));
					_desc.Triangles.VertexBuffer.StrideInBytes = sizeof(Resource::AnimatedVertex);	// 先頭の座標だけをこの間隔で読む
					_desc.Triangles.VertexCount = _vertexCount;
					_desc.Triangles.VertexFormat = DXGI_FORMAT_R32G32B32_FLOAT;

					// インデックスバッファ
					_desc.Triangles.IndexBuffer =
						m_pMeshBufferAllocator->GetIndexBuffer().GetGPUVirtualAddress() +
						sizeof(uint32_t) * (_subset.faceStart * 3 + _pMesh->GetRtData().indexHandle.startIndex);
					_desc.Triangles.IndexCount = _subset.faceCount * 3;
					_desc.Triangles.IndexFormat = DXGI_FORMAT_R32_UINT;

					_descVec.push_back(_desc);
				}
				_pData->meshDataVec.back().instanceBLAS.CreateDynamic(
					_pDevice,
					_pCmdList,
					_descVec
				);
				_pData->meshDataVec.back().meshIndex = _meshIndex;
			}
		}

		m_pRenderDevice->SubmitDirectCommandList(_pCmdList);

		// 処理が終われば命令を解放
		_initRequestVec.clear();
	}
	//------------------------------------------------------------------------------------------
	// テクスチャのSRV番号を引く。引けなければ -1
	//
	// シェーダーは負の番号を「テクスチャ無し」として扱う(MeshGBufferPS など)。
	// 次のどれでも -1 を返し、落とさずに素の値で描かせる。
	//   ・テクスチャを持たないマテリアル(法線マップ無しなど)
	//   ・非同期ロード中 : スロットには空の実体が入っていて、SRVはまだ無い
	//   ・読み込み失敗
	// (ログを切ったビルドでは ERRLOG が消えるので、ここで止めずに素通りさせる)
	//------------------------------------------------------------------------------------------
	int DrawSubmitter::GetSRVIndexFromTextureHandle(const Handle<Resource::Texture>& a_texHandle) const
	{
		auto& _resManager = (*m_pResourceManager);
		if (!_resManager.IsReady(a_texHandle)) return -1;

		const auto* _pTex = _resManager.Get(a_texHandle);
		if (!_pTex) return -1;

		const auto& _srv = _pTex->GetSRV();
		if (!_srv.IsValid()) return -1;

		return static_cast<int>(_srv.GetIndex());
	}

	// 描画コマンドのメッシュとマテリアルを引く。シェーディングモデルは引かない
	// (シェーディングモデルを持たないマテリアルも描けるように)
	bool DrawSubmitter::FetchDrawResources(
		const Resource::Model& a_model,
		const Resource::ModelDrawCommand& a_cmd,
		const Resource::Mesh*& a_pOutMesh,
		const Resource::Material*& a_pOutMaterial)
	{
		// メッシュとマテリアル(どちらもモデルの中)
		a_pOutMesh = a_model.GetMesh(a_cmd.meshIndex);
		if (!a_pOutMesh) return false;

		a_pOutMaterial = a_model.GetMaterial(a_cmd.materialIndex);
		if (!a_pOutMaterial) return false;

		return true;
	}

	//------------------------------------------------------------------------------------------
	// キャッシュが持つマテリアルを、このフレームの描画リストへ写す
	//
	// 描画リストはフレームごとに空になるので、写すのは毎フレーム要る。
	// ただし同じフレームに同じモデルを何体描いても、写すのは最初の1回だけ(モデルの数 × マテリアルの数)
	//------------------------------------------------------------------------------------------
	uint32_t DrawSubmitter::PushModelMaterials(Resource::DrawCommandCache& a_cache)
	{
		const uint64_t _frameSerial = m_pDrawLists->GetFrameSerial();
		if (a_cache.pushedFrameSerial == _frameSerial) return a_cache.pushedOffset;

		// 続けて積むので、先頭からの番号がマテリアルの番号になる
		uint32_t _offset = 0;
		for (size_t _i = 0; _i < a_cache.materials.size(); ++_i)
		{
			const UINT _index = m_pDrawLists->AddMeshMaterial(a_cache.materials[_i]);
			if (_i == 0) _offset = _index;
		}

		a_cache.pushedFrameSerial = _frameSerial;
		a_cache.pushedOffset = _offset;
		return _offset;
	}

	MeshMaterial DrawSubmitter::BuildMeshMaterial(const Resource::Material& a_material, bool& a_rIsComplete) const
	{
		const Resource::MaterialRenderData& _rd = a_material.GetRenderData();

		// テクスチャの SRV 番号 : 指しているのにまだ引けないものがあれば、そろうまで作り直させる
		auto _srvIndex = [&](Resource::StandardPBR::ETexture a_slot) -> int
			{
				const Handle<Resource::Texture>& _texHandle = _rd.textures[a_slot];
				const int _index = GetSRVIndexFromTextureHandle(_texHandle);
				if (_texHandle.IsValid() && _index < 0) a_rIsComplete = false;
				return _index;
			};

		MeshMaterial _meshMaterial = {};
		_meshMaterial.baseColor = _rd.baseColor;
		_meshMaterial.emissive = _rd.emissive;
		_meshMaterial.emissiveAdd = Math::Vector3(0.0f, 0.0f, 0.0f);	// 自己発光は個体ごと(インスタンスデータ)
		_meshMaterial.metallic = _rd.metallic;
		_meshMaterial.roughness = _rd.roughness;
		_meshMaterial.albedoIndex = _srvIndex(Resource::StandardPBR::BASE_COLOR_TEX);
		_meshMaterial.metaRoughnessIndex = _srvIndex(Resource::StandardPBR::META_ROUGH_TEX);
		_meshMaterial.emissiveIndex = _srvIndex(Resource::StandardPBR::EMISSIVE_TEX);
		_meshMaterial.normalIndex = _srvIndex(Resource::StandardPBR::NORMAL_TEX);
		return _meshMaterial;
	}

	//------------------------------------------------------------------------------------------
	// 描画コマンドのキャッシュを用意する
	//
	// 描画コマンドごとに、メッシュシェーダーが引く位置・ノードの行列・PSO の印・どちらのキューか、
	// パスごとに PSO の番号とソートキーを覚えておく。作り直すのは次のときだけ。
	//   ・モデルの中身が変わった(版)・マテリアルの値が変わった(透明モードと PSO の印が変わりうる)
	//   ・パスの一覧が変わった(組み直し・カメラの増減。パス番号と PSO が変わる)
	//   ・まだ作れない PSO・まだ引けないテクスチャがある(読み込み中)。そろうまでフレームごとに1回作り直す
	// マテリアルも GPU が読む形(MeshMaterial)で一緒に作る
	//------------------------------------------------------------------------------------------
	Resource::DrawCommandCache& DrawSubmitter::PrepareDrawCommandCache(
		const Resource::Model& a_model,
		const Handle<Resource::Model>& a_modelHandle)
	{
		Resource::DrawCommandCache& _cache = a_model.RefDrawCommandCache();
		const uint64_t _frameSerial = m_pDrawLists->GetFrameSerial();
		const uint64_t _passVersion = m_pCameraPipelines->GetGeometryPassVersion();

		const bool _isStale =
			_cache.builtRevision != a_model.GetRevision() ||
			_cache.builtMaterialRevision != a_model.GetMaterialRevision() ||
			_cache.builtPassVersion != _passVersion ||
			(!_cache.isComplete && _cache.builtFrameSerial != _frameSerial);
		if (!_isStale) return _cache;

		const auto& _drawCmdVec = a_model.GetDrawCommandVec();
		const auto& _nodeVec = a_model.GetOriginalNodeVec();

		_cache.commands.assign(_drawCmdVec.size(), {});
		_cache.passes.clear();
		_cache.isComplete = true;

		// マテリアル(モデルのマテリアルと同じ並び)。中身が変わったので、このフレームにも写し直させる
		_cache.materials.resize(a_model.GetMaterialCount());
		for (size_t _i = 0; _i < _cache.materials.size(); ++_i)
		{
			const Resource::Material* _pMaterial = a_model.GetMaterial(Resource::MaterialIndex(static_cast<uint16_t>(_i)));
			_cache.materials[_i] = _pMaterial ? BuildMeshMaterial(*_pMaterial, _cache.isComplete) : MeshMaterial{};
		}
		_cache.pushedFrameSerial = std::numeric_limits<uint64_t>::max();

		for (size_t _cmdIndex = 0; _cmdIndex < _drawCmdVec.size(); ++_cmdIndex)
		{
			const auto& _cmd = _drawCmdVec[_cmdIndex];
			Resource::DrawCommandRenderCache& _out = _cache.commands[_cmdIndex];

			// メッシュとマテリアル(引けなければこのコマンドは描かない)
			const Resource::Mesh* _pMesh = a_model.GetMesh(_cmd.meshIndex);
			if (!_pMesh || !_pMesh->HasMeshShaderData() || !_pMesh->HasRtData()) continue;
			const Resource::Material* _pMaterial = a_model.GetMaterial(_cmd.materialIndex);
			if (!_pMaterial) continue;
			if (_cmd.nodeIndex >= _nodeVec.size()) continue;

			const auto& _msData = _pMesh->GetMeshShaderData();
			if (_cmd.subIdx >= _msData.subsetMeshlets.size()) continue;
			const auto& _subsetMeshlet = _msData.subsetMeshlets[_cmd.subIdx];
			const Resource::MaterialRenderData& _material = _pMaterial->GetRenderData();

			_out.nodeMat = _nodeVec[_cmd.nodeIndex].worldTransform;
			_out.pMesh = _pMesh;
			_out.meshletOffset = _msData.meshletHandle.startIndex + _subsetMeshlet.meshletOffset;
			_out.meshletCount = _subsetMeshlet.meshletCount;
			_out.cullStart = _msData.cullDataHandle.startIndex + _subsetMeshlet.cullOffset;
			_out.vertexOffset = _pMesh->GetRtData().vertexHandle.startIndex;
			_out.uviOffset = _msData.uniqueVertexIndicesHandle.startIndex;
			_out.primitiveOffset = _msData.primitiveIndicesHandle.startIndex;

			// PSO の印 : 静的モデル + マテリアルから出るもの(アルファで抜くか など)
			_out.permutationFlags = static_cast<uint32_t>(EShaderPermutationFlags::Static) | _material.permutationFlags;

			// 透明モードでキューを決める(Mask はアルファで抜くだけなので不透明と同じ)
			_out.isTransparent = (_material.alphaMode == Resource::EAlpha::Blend);
			const EGeometryQueue _queue = _out.isTransparent ? EGeometryQueue::Transparent : EGeometryQueue::Opaque;

			// パスごとの PSO とソートキー
			_out.passBegin = static_cast<uint32_t>(_cache.passes.size());
			for (auto* _pPipelinePass : m_pCameraPipelines->GetGeometryPasses(_queue))
			{
				if (!_pPipelinePass) continue;

				PSOKey _pipelineKey = {};
				_pipelineKey.permutationFlags = _out.permutationFlags | static_cast<uint32_t>(EShaderPermutationFlags::MeshShader);
				_pipelineKey.psHandle = _pPipelinePass->GetDefaultPSHandle();

				const auto _psoHandle = _pPipelinePass->RefPipelineBuilder().Request(_pipelineKey, m_pPipelineStateManager, *m_pResourceManager);
				if (!_psoHandle.IsValid())
				{
					// シェーダーがまだ読めていない : このパスは飛ばし、次のフレームで作り直す
					_cache.isComplete = false;
					continue;
				}

				RenderSortKey _sortKey = {};
				_sortKey.value = 0;
				if (_out.isTransparent)
				{
					_sortKey.transparentBits.psoID = _psoHandle.GetIndex();
					_sortKey.transparentBits.passIndex = _pPipelinePass->GetPassIndex();
				}
				else
				{
					_sortKey.bits.subIndex = _cmd.subIdx;
					_sortKey.bits.meshID = MakeSortID(a_modelHandle, _cmd.meshIndex.value);
					_sortKey.bits.materialID = MakeSortID(a_modelHandle, _cmd.materialIndex.value);
					_sortKey.bits.psoID = _psoHandle.GetIndex();
					_sortKey.bits.passIndex = _pPipelinePass->GetPassIndex();
				}

				Resource::DrawPassRenderCache _passCache = {};
				_passCache.sortKey = _sortKey.value;
				_passCache.psoID = _psoHandle.GetIndex();
				_cache.passes.push_back(_passCache);
			}
			_out.passCount = static_cast<uint32_t>(_cache.passes.size()) - _out.passBegin;
			_out.isValid = true;
		}

		_cache.builtRevision = a_model.GetRevision();
		_cache.builtMaterialRevision = a_model.GetMaterialRevision();
		_cache.builtPassVersion = _passVersion;
		_cache.builtFrameSerial = _frameSerial;
		return _cache;
	}

	void DrawSubmitter::RegisterDrawCommandToPasses(
		const Handle<Resource::Model>& a_modelHandle,
		const Resource::ModelDrawCommand& a_cmd,
		const Resource::Mesh* a_pMesh,
		const Resource::Material& a_material,
		uint32_t a_materialOffset,
		const Math::Matrix& a_mat,
		const Math::Matrix& a_prevMat,
		bool a_isAnimation,
		uint32_t a_animatedVertexStart,
		const Math::Color& a_albedoScale,
		const Math::Vector3& a_emissiveScale,
		const Math::Vector3& a_emissiveAdd,
		PSOKey a_psoKey,
		uint32_t a_lodStart,
		uint32_t a_lodCount,
		float a_fade)
	{
		// マテリアルの透明モードで、どちらのキューへ流すかを決める。
		// Mask はアルファで抜くだけで前後関係は不透明と同じ扱いなので Opaque
		const EGeometryQueue _queue = (a_material.GetRenderData().alphaMode == Resource::EAlpha::Blend)
			? EGeometryQueue::Transparent
			: EGeometryQueue::Opaque;
		RegisterDrawCommandToPasses(
			_queue, a_modelHandle, a_cmd, a_pMesh, a_material, a_materialOffset,
			a_mat, a_prevMat, a_isAnimation, a_animatedVertexStart, 
			a_albedoScale, a_emissiveScale, a_emissiveAdd, a_psoKey,
			a_lodStart, a_lodCount, a_fade
		);
	}

	void DrawSubmitter::RegisterDrawCommandToPasses(const EGeometryQueue& a_eGeoQue, const Handle<Resource::Model>& a_modelHandle, const Resource::ModelDrawCommand& a_cmd, const Resource::Mesh* a_pMesh, const Resource::Material& /*a_material*/, uint32_t a_materialOffset, const Math::Matrix& a_mat, const Math::Matrix& a_prevMat, bool a_isAnimation, uint32_t a_animatedVertexStart, const Math::Color& a_albedoScale, const Math::Vector3& a_emissiveScale, const Math::Vector3& a_emissiveAdd, PSOKey a_psoKey, uint32_t a_lodStart, uint32_t a_lodCount, float a_fade)
	{
		const EGeometryQueue _queue = a_eGeoQue;

		//------------------------------------------------------------------------------------------
		// フェード(カメラに近い障害物・自機など)
		//
		// 値はインスタンスデータに載せ、GBuffer のピクセルシェーダーがディザーで画素を捨てる。
		// GBuffer は ZPre の深度と EQUAL で比べるので、ZPre でも同じ画素を捨てないと
		// 捨てた画素に自分の深度が残り、後ろの物まで描かれなくなる。
		// 深度だけのパスはふだんピクセルシェーダーを持たないので、フェード中だけ
		// 別の PSO(DitherFade)にして、ディザー用のピクセルシェーダーを張らせる。
		// 完全に見えているもの(1)は通常の PSO のまま
		//------------------------------------------------------------------------------------------
		const float _fade = std::clamp(a_fade, 0.0f, 1.0f);
		if (_fade < 1.0f)
		{
			a_psoKey.permutationFlags |= static_cast<uint32_t>(EShaderPermutationFlags::DitherFade);
		}

		// 計測(有効なときだけ)。ここまでの準備は行列などと同じ区間に数える
		uint64_t _tick = BeginTiming();

		const auto& _msData = a_pMesh->GetMeshShaderData();
		const auto& _subsetMeshlet = _msData.subsetMeshlets[a_cmd.subIdx];
		const bool _isTransparent = (_queue == EGeometryQueue::Transparent);

		//------------------------------------------------------------------------------------------
		// インスタンスのデータは、パスをまたいで1つを共有する
		//
		// パスに依存する値を持たない(ワールド行列・メッシュレットの位置・マテリアルの位置だけ)。
		// パスごとに作ると、同じ中身がパスの数 × カメラの数だけGPUバッファへ積まれる。
		// 作るのは最初にアイテムを積めたパスのときだけ(PSOが無くて1つも積めなければ作らない)。
		// マテリアルはモデルごとに写してある(PushModelMaterials)ので、ここでは位置を指すだけ。
		// 個体ごとの色の倍率はインスタンスデータに持たせ、シェーダーで掛ける
		//------------------------------------------------------------------------------------------
		constexpr UINT NOT_CREATED = UINT_MAX;
		UINT _meshInstanceIndex = NOT_CREATED;
		auto _acquireInstanceIndex = [&]() -> UINT
			{
				if (_meshInstanceIndex != NOT_CREATED) return _meshInstanceIndex;

				MeshInstanceData _meshInstanceData = {};
				_meshInstanceData.worldMat = a_mat.Transpose();
				_meshInstanceData.prevWorldMat = a_prevMat.Transpose();
				_meshInstanceData.materialOffset = a_materialOffset + a_cmd.materialIndex.value;
				_meshInstanceData.colorScale = a_albedoScale;
				_meshInstanceData.emissiveScale = a_emissiveScale;
				_meshInstanceData.emissiveAdd = a_emissiveAdd;
				_meshInstanceData.meshletOffset = _msData.meshletHandle.startIndex + _subsetMeshlet.meshletOffset;
				_meshInstanceData.vertexOffset = a_pMesh->GetRtData().vertexHandle.startIndex;
				_meshInstanceData.uviOffset = _msData.uniqueVertexIndicesHandle.startIndex;
				_meshInstanceData.primitiveOffset = _msData.primitiveIndicesHandle.startIndex;
				_meshInstanceData.cullStart = _msData.cullDataHandle.startIndex + _subsetMeshlet.cullOffset;
				_meshInstanceData.meshletCount = _subsetMeshlet.meshletCount;
				_meshInstanceData.animatedVertexStart = a_animatedVertexStart;
				_meshInstanceData.isAnimated = a_isAnimation ? 1 : 0;
				_meshInstanceData.lodStart = a_lodStart;
				_meshInstanceData.lodCount = a_lodCount;
				_meshInstanceData.fade = _fade;

				_meshInstanceIndex = m_pDrawLists->AddInstanceData(_meshInstanceData);
				return _meshInstanceIndex;
			};

		// モデルを受け取るパスへアイテムを流す。
		// パスごとにPSOもパス番号も違うので、アイテム自体はパスの数だけ積む
		LapTiming(ESubmitSection::Transform, _tick);

		for (auto* _pPipelinePass : m_pCameraPipelines->GetGeometryPasses(_queue))
		{
			if (!_pPipelinePass) continue;

			PSOKey _pipelineKey = a_psoKey;
			_pipelineKey.permutationFlags |= static_cast<uint32_t>(Engine::Graphics::EShaderPermutationFlags::MeshShader);
			_pipelineKey.psHandle = _pPipelinePass->GetDefaultPSHandle();

			auto _psoHandle = _pPipelinePass->RefPipelineBuilder().Request(_pipelineKey, m_pPipelineStateManager, *m_pResourceManager);
			LapTiming(ESubmitSection::PSORequest, _tick);

			// PSOを作れなかったアイテムは積まない : 描くときに引く先が無い。
			//
			// 番号そのものはハンドルと同じ16bitをソートキーに持たせてあるので、
			// もう「収まらない」ことは起きない。弾くのは無効ハンドルだけ。
			// ここは1フレームに何万回も通るので警告は出さない。
			// 理由(シェーダーがまだ読めていない等)は PipelineStateManager が
			// PSOごとに1回だけ知らせている
			if (!_psoHandle.IsValid()) continue;

			// インスタンスデータはパスをまたいで1回だけ作る(2つ目のパスからは番号を返すだけ)
			const UINT _instanceIndex = _acquireInstanceIndex();
			LapTiming(ESubmitSection::InstanceData, _tick);

			Engine::Graphics::LightWeightDrawItem _item = {};
			_item.modelHandle = a_modelHandle;
			_item.meshIndex = a_cmd.meshIndex;
			_item.isAnimation = a_isAnimation;
			_item.subIndex = a_cmd.subIdx;
			_item.meshInstanceIndex = _instanceIndex;
			_item.subsetMeshletCount = _subsetMeshlet.meshletCount;
			_item.psoID = _psoHandle.GetIndex();

			// ソートキー。
			// 半透明は奥から手前へ描かないと重なりが崩れるので、深さで並べる。
			// 深さはカメラが確定してから(SortItems の直前に)決めるので、ここでは位置だけ控える
			if (_isTransparent)
			{
				_item.isTransparent = true;
				_item.sortPos = { a_mat._41, a_mat._42, a_mat._43 };
				_item.sortKey.transparentBits.psoID = _psoHandle.GetIndex();
				_item.sortKey.transparentBits.passIndex = _pPipelinePass->GetPassIndex();
			}
			else
			{
				_item.sortKey.bits.subIndex = a_cmd.subIdx;
				// メッシュとマテリアルはモデルの中の番号なので、モデルの番号と混ぜてから詰める(溢れても並びが甘くなるだけ)
				_item.sortKey.bits.meshID = MakeSortID(a_modelHandle, a_cmd.meshIndex.value);
				_item.sortKey.bits.materialID = MakeSortID(a_modelHandle, a_cmd.materialIndex.value);
				_item.sortKey.bits.psoID = _psoHandle.GetIndex();
				_item.sortKey.bits.passIndex = _pPipelinePass->GetPassIndex();
			}

			m_pDrawLists->AddItem(_item);
			if (m_isTiming) m_timing.itemCount++;
			LapTiming(ESubmitSection::AddItem, _tick);
		}
	}

	void DrawSubmitter::PushMeshLodData(
		const Resource::Model& a_model,
		size_t a_cmdIndex,
		const Resource::ModelDrawCommand& a_baseCmd,
		const Resource::Mesh* a_pBaseMesh,
		const Math::Vector4& a_worldSphere,
		uint32_t& a_outStart,
		uint32_t& a_outCount)
	{
		a_outStart = 0;
		a_outCount = 0;

		const auto& _lodModels = a_model.GetLodModels();
		const auto& _lodLevels = a_model.GetLodLevelVec();
		const size_t _levelCount = (std::min)({ _lodModels.size(), _lodLevels.size(), Resource::MAX_MODEL_LOD_LEVELS });
		if (_levelCount == 0 || !a_pBaseMesh) return;

		// メッシュの位置をそのまま段へ写す(インスタンスデータと同じ求め方)
		auto _fillFromMesh = [](MeshLodData& a_out, const Resource::Mesh& a_mesh, const Resource::SubsetMeshletData& a_subset)
			{
				const auto& _msData = a_mesh.GetMeshShaderData();
				a_out.meshletOffset = _msData.meshletHandle.startIndex + a_subset.meshletOffset;
				a_out.meshletCount = a_subset.meshletCount;
				a_out.cullStart = _msData.cullDataHandle.startIndex + a_subset.cullOffset;
				a_out.vertexOffset = a_mesh.GetRtData().vertexHandle.startIndex;
				a_out.uviOffset = _msData.uniqueVertexIndicesHandle.startIndex;
				a_out.primitiveOffset = _msData.primitiveIndicesHandle.startIndex;
			};

		const auto& _baseSubset = a_pBaseMesh->GetMeshShaderData().subsetMeshlets[a_baseCmd.subIdx];

		// 増幅シェーダーは LOD0 のメッシュレット数でグループを起こす(1グループ32枚)。
		// それより多いメッシュレットを持つ段は描き切れないので、その段も LOD0 で描く
		const uint32_t _maxMeshletCount = ((_baseSubset.meshletCount + 31u) / 32u) * 32u;

		std::array<MeshLodData, Resource::MAX_MODEL_LOD_LEVELS> _levels = {};
		for (size_t _k = 0; _k < _levelCount; ++_k)
		{
			MeshLodData& _level = _levels[_k];
			_level.boundingSphere = a_worldSphere;
			_level.screenSize = _lodLevels[_k].screenSize;

			// 既定は LOD0 と同じもの : 段のモデルがまだ読めていない・描き切れないとき
			_fillFromMesh(_level, *a_pBaseMesh, _baseSubset);

			const Resource::Model* _pLodModel = m_pResourceManager->Get(_lodModels[_k]);
			if (!_pLodModel) continue;

			// LOD0 と同じ番号の描画コマンドが、この段の代わりのサブセット。
			// 無ければこの段ではこのサブセットを描かない(粗い段でまとめて消した部品など)
			const auto& _lodCmdVec = _pLodModel->GetDrawCommandVec();
			if (a_cmdIndex >= _lodCmdVec.size())
			{
				_level.meshletCount = 0;
				continue;
			}

			const auto& _lodCmd = _lodCmdVec[a_cmdIndex];
			const Resource::Mesh* _pLodMesh = _pLodModel->GetMesh(_lodCmd.meshIndex);
			if (!_pLodMesh) continue;

			const auto& _lodSubsetVec = _pLodMesh->GetMeshShaderData().subsetMeshlets;
			if (_lodCmd.subIdx >= _lodSubsetVec.size()) continue;

			const auto& _lodSubset = _lodSubsetVec[_lodCmd.subIdx];
			if (_lodSubset.meshletCount > _maxMeshletCount) continue;

			_fillFromMesh(_level, *_pLodMesh, _lodSubset);
		}

		// 表に収まらなければ LOD0 だけで描く
		UINT _start = 0;
		if (!m_pDrawLists->AddMeshLodData(std::span<const MeshLodData>(_levels.data(), _levelCount), _start)) return;

		a_outStart = _start;
		a_outCount = static_cast<uint32_t>(_levelCount);
	}
}
