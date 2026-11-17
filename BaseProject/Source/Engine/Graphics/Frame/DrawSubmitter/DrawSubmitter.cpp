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
		// 文字列を行へ切る : 改行(\n)で区切り、復帰(\r)は捨てる
		std::vector<std::vector<uint32_t>> SplitLines(std::string_view a_utf8Text)
		{
			std::vector<std::vector<uint32_t>> _lines = { {} };

			for (const uint32_t _codePoint : Core::String::ToCodePoints(a_utf8Text))
			{
				if (_codePoint == '\r') continue;		// 復帰は送りを持たない
				if (_codePoint == '\n')
				{
					_lines.emplace_back();
					continue;
				}
				_lines.back().push_back(_codePoint);
			}

			return _lines;
		}

		// 1行ぶんの幅(px, フォント基準サイズ)を測る
		float MeasureLine(
			Resource::Font& a_font,
			const std::vector<uint32_t>& a_line,
			float a_charSpacingInFontUnit)
		{
			float _width = 0.0f;
			uint32_t _prev = 0;

			for (const uint32_t _codePoint : a_line)
			{
				const Resource::Glyph* _pGlyph = a_font.RequestGlyph(_codePoint);
				if (_pGlyph == nullptr) continue;

				if (_prev != 0) _width += a_font.GetKerning(_prev, _codePoint);
				_width += _pGlyph->xAdvance + a_charSpacingInFontUnit;

				_prev = _codePoint;
			}

			return _width;
		}

		// ソートキーの欄(14bit)へ入れる値 : モデルの番号と、モデルの中の番号を混ぜる。
		// 並べ替えとまとめのためだけの値で、ここから実体は引かない(溢れて被っても並びが少し甘くなるだけ)
		uint64_t MakeSortID(const Handle<Resource::Model>& a_modelHandle, uint16_t a_localIndex)
		{
			constexpr uint64_t SORT_ID_MASK = (1ull << 14) - 1;
			return ((static_cast<uint64_t>(a_modelHandle.GetIndex()) << 4) ^ a_localIndex) & SORT_ID_MASK;
		}

		// 度で回す : UIAnchor::IsPointInside と同じ向き(時計回り)
		Math::Vector2 RotateDeg(const Math::Vector2& a_value, float a_degree)
		{
			if (a_degree == 0.0f) return a_value;

			const float _rad = DirectX::XMConvertToRadians(a_degree);
			const float _cos = std::cos(_rad);
			const float _sin = std::sin(_rad);

			return {
				a_value.x * _cos - a_value.y * _sin,
				a_value.x * _sin + a_value.y * _cos
			};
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

		// モデルが持っている描画コマンド（サブセット）を展開
		const auto& _drawCmdVec = _pModel->GetDrawCommandVec();
		LapTiming(ESubmitSection::ModelLookup, _tick);

		// マテリアル : モデルごとに引き終わった値を、このフレームに1回だけ積む
		uint32_t _materialOffset = 0;
		const Resource::MaterialRenderCache& _materials = PrepareModelMaterials(*_pModel, _materialOffset);
		LapTiming(ESubmitSection::Material, _tick);

		//----------------------------------------------------------------------------------
		// 描画コマンドのキャッシュを読む経路(ふつうはこちら)
		//
		// メッシュレットの位置・ノードの行列・PSO・ソートキーはモデルが覚えている(PrepareDrawCommandCache)。
		// ここで1体ごとに作るのは、ワールド行列・インスタンスデータ・描画アイテムだけ。
		// フェード中(ディザーで抜く)は PSO が変わるので、下の毎回引く経路で積む
		//----------------------------------------------------------------------------------
		if (a_desc.fade >= 1.0f)
		{
			const Resource::DrawCommandCache& _cache = PrepareDrawCommandCache(*_pModel, a_desc.modelHandle, _materials);
			LapTiming(ESubmitSection::FetchResources, _tick);

			const size_t _cmdNum = (std::min)(_drawCmdVec.size(), _cache.commands.size());
			for (size_t _cmdIndex = 0; _cmdIndex < _cmdNum; ++_cmdIndex)
			{
				const auto& _cmd = _drawCmdVec[_cmdIndex];
				const Resource::DrawCommandRenderCache& _cmdCache = _cache.commands[_cmdIndex];
				if (!_cmdCache.isValid || _cmdCache.passCount == 0) continue;

				// 行列と LOD の段
				const Math::Matrix _mat = _cmdCache.nodeMat * a_desc.worldMat;
				const Math::Matrix _prevMat = _cmdCache.nodeMat * _prevWorldMat;

				uint32_t _lodStart = 0;
				uint32_t _lodCount = 0;
				if (_hasLod)
				{
					PushMeshLodData(*_pModel, _cmdIndex, _cmd, _cmdCache.pMesh, _worldSphere, _lodStart, _lodCount);
				}
				LapTiming(ESubmitSection::Transform, _tick);

				// インスタンスデータ : パスをまたいで1つを共有する
				MeshInstanceData _instance = {};
				_instance.worldMat = _mat.Transpose();
				_instance.prevWorldMat = _prevMat.Transpose();
				_instance.materialOffset = _materialOffset + _cmd.materialIndex.value;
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
				LapTiming(ESubmitSection::InstanceData, _tick);

				// 描画アイテム : パスの数だけ。PSO とソートキーは覚えたものを写す
				for (uint32_t _passNo = 0; _passNo < _cmdCache.passCount; ++_passNo)
				{
					const Resource::DrawPassRenderCache& _passCache = _cache.passes[_cmdCache.passBegin + _passNo];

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
				LapTiming(ESubmitSection::AddItem, _tick);
			}
			return;
		}

		//----------------------------------------------------------------------------------
		// 毎回引く経路(フェード中)
		//----------------------------------------------------------------------------------
		for (size_t _cmdIndex = 0; _cmdIndex < _drawCmdVec.size(); ++_cmdIndex)
		{
			const auto& _cmd = _drawCmdVec[_cmdIndex];

			// -----------------------------------------------------
			// リソースの取得と検証
			// -----------------------------------------------------
			const Resource::Mesh* _pMesh = nullptr;
			const Resource::ResolvedMaterial* _pMaterial = nullptr;
			const bool _isFetched = FetchDrawResources(*_pModel, _materials, _cmd, _pMesh, _pMaterial);
			LapTiming(ESubmitSection::FetchResources, _tick);
			if (!_isFetched) continue;

			// -----------------------------------------------------
			// 行列計算
			// -----------------------------------------------------
			Math::Matrix _nodeTransMat(_pModel->GetOriginalNodeVec()[_cmd.nodeIndex].worldTransform);
			Math::Matrix _mat = _nodeTransMat * a_desc.worldMat;
			Math::Matrix _prevMat = _nodeTransMat * _prevWorldMat;

			// -----------------------------------------------------
			// PermutationFlags の構築
			// -----------------------------------------------------
			// この経路は静的モデル専用(アニメーションするモデルはボーンを受け取る方の SubmitModel)
			constexpr bool IS_ANIMATION = false;
			uint32_t _flags = static_cast<uint32_t>(Engine::Graphics::EShaderPermutationFlags::None);
			_flags |= static_cast<uint32_t>(Engine::Graphics::EShaderPermutationFlags::Static);

			// マテリアルから出る印(アルファで抜くか など)
			_flags |= _pMaterial->permutationFlags;

			Engine::Graphics::PSOKey _psoKey = {};
			_psoKey.permutationFlags = _flags;

			// -----------------------------------------------------
			// LOD の段 : どの段で描くかは増幅シェーダーがパスごとに決める
			// -----------------------------------------------------
			uint32_t _lodStart = 0;
			uint32_t _lodCount = 0;
			if (_hasLod)
			{
				PushMeshLodData(*_pModel, _cmdIndex, _cmd, _pMesh, _worldSphere, _lodStart, _lodCount);
			}

			// -----------------------------------------------------
			// 各パスへの描画アイテム登録(共通処理)。中の区間はあちらで数える
			// -----------------------------------------------------
			RegisterDrawCommandToPasses(
				a_desc.modelHandle, _cmd, _pMesh, *_pMaterial, _materialOffset,
				_mat, _prevMat,
				IS_ANIMATION, 0 /*animatedVertexStart*/,
				a_desc.colorScale, a_desc.emissiveScale, a_desc.bloomAdd, _psoKey,
				_lodStart, _lodCount, a_desc.fade);
			_tick = BeginTiming();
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

		// マテリアル : モデルごとに引き終わった値を、このフレームに1回だけ積む
		uint32_t _materialOffset = 0;
		const Resource::MaterialRenderCache& _materials = PrepareModelMaterials(*_pModel, _materialOffset);

		// モデルが持っている描画コマンド（サブセット）を展開
		const auto& _drawCmdVec = _pModel->GetDrawCommandVec();
		for (const auto& _cmd : _drawCmdVec)
		{
			// メッシュ・マテリアルの取得と検証
			const Resource::Mesh* _pMesh = nullptr;
			const Resource::ResolvedMaterial* _pMaterial = nullptr;
			if (!FetchDrawResources(*_pModel, _materials, _cmd, _pMesh, _pMaterial)) continue;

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
			_flags |= _pMaterial->permutationFlags;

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

		// マテリアル : モデルごとに引き終わった値を、このフレームに1回だけ積む
		uint32_t _materialOffset = 0;
		const Resource::MaterialRenderCache& _materials = PrepareModelMaterials(*_pModel, _materialOffset);

		// モデルが持っている描画コマンド（サブセット）を展開
		const auto& _drawCmdVec = _pModel->GetDrawCommandVec();

		for (const auto& _cmd : _drawCmdVec)
		{
			// -----------------------------------------------------
			// リソースの取得と検証
			// -----------------------------------------------------
			const Resource::Mesh* _pMesh = nullptr;
			const Resource::ResolvedMaterial* _pMaterial = nullptr;
			if (!FetchDrawResources(*_pModel, _materials, _cmd, _pMesh, _pMaterial)) continue;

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
			_flags |= _pMaterial->permutationFlags;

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

	void DrawSubmitter::SubmitUI(const SpriteSubmitDesc& a_desc)
	{
		auto& _resourceManager = (*m_pResourceManager);

		// 読み込みが終わっていないものは、そのフレームは描かない。
		// 非同期ロード中のスロットには空の実体が入っているため、
		// ポインタのnullチェックだけでは弾けない
		if (!_resourceManager.IsReady(a_desc.texHandle)) return;

		auto* _pTex = _resourceManager.Get(a_desc.texHandle);
		if (!_pTex) return;

		// 効果のノイズ : 指定が無い・まだ届いていないときはシェーダー内のノイズで代わりにする
		// (届くまで描かないと、ディゾルブの最中にUIごと消えてしまうため)
		uint32_t _noiseTexIndex = UI_NOISE_TEX_NONE;
		if (a_desc.effect.noiseTexHandle.IsValid() && _resourceManager.IsReady(a_desc.effect.noiseTexHandle))
		{
			if (const auto* _pNoise = _resourceManager.Get(a_desc.effect.noiseTexHandle))
			{
				_noiseTexIndex = _pNoise->GetSRV().GetIndex();
			}
		}

		// サイズは呼び出し側の指定値をそのまま使う
		PushUIData(_pTex->GetSRV().GetIndex(), _noiseTexIndex, a_desc);
	}

	//------------------------------------------------------------------------------------------
	// 文字列を1文字ずつUIとして積む
	//
	// グリフの位置は pixelPos からのずれ(回転前)で組み、ずれを回してから積む。
	// クアッド自体も同じ角度で回すので、文字列全体が1枚として回る。
	// 湾曲も文字ごとに「弧の頂点からの中心のずれ」を渡すので、全部の文字が同じ1本の弧に乗る
	//------------------------------------------------------------------------------------------
	void DrawSubmitter::SubmitString(const FontSubmitDesc& a_desc)
	{
		if (a_desc.text.empty()) return;
		if (a_desc.color.a <= 0.0f) return;

		auto& _resourceManager = (*m_pResourceManager);

		// 読み込みが終わっていないものは、そのフレームは描かない
		if (!a_desc.fontHandle.IsValid()) return;
		if (!_resourceManager.IsReady(a_desc.fontHandle)) return;

		// グリフは要求された時点で焼くので、参照は書き込み可能で引く
		Resource::Font* _pFont = _resourceManager.Ref(a_desc.fontHandle);
		if (_pFont == nullptr || !_pFont->IsValid()) return;

		const float _atlasSize = static_cast<float>(_pFont->GetAtlasSize());
		if (_atlasSize <= 0.0f) return;

		// 基準サイズ(64px)で焼いたものを、出したい大きさへ縮小する
		const float _fontScale = _pFont->GetScaleForSize(a_desc.fontPixelSize);
		if (_fontScale <= 1e-6f) return;

		// 字間はピクセル指定なので、測るときはフォント基準サイズへ戻して足す
		const float _charSpacingInFontUnit = a_desc.charSpacing / _fontScale;

		const auto _lines = SplitLines(a_desc.text);

		const float _lineHeight = _pFont->GetLineHeight() * a_desc.lineSpacing;
		const float _ascent = _pFont->GetAscent();

		// ブロック全体の大きさ : ピボットを当てる基準になる
		float _blockWidth = 0.0f;
		std::vector<float> _lineWidthVec;
		_lineWidthVec.reserve(_lines.size());
		for (const auto& _line : _lines)
		{
			const float _lineWidth = MeasureLine(*_pFont, _line, _charSpacingInFontUnit);
			_lineWidthVec.push_back(_lineWidth);
			_blockWidth = std::max(_blockWidth, _lineWidth);
		}
		const float _blockHeight = _lineHeight * static_cast<float>(_lines.size());

		// ピボットはブロック全体に対して効かせる
		const Math::Vector2 _blockTopLeft = {
			-a_desc.pivot.x * _blockWidth * _fontScale,
			-a_desc.pivot.y * _blockHeight * _fontScale
		};

		// 1文字ぶんの描画命令 : 文字ごとに変わらないものはここで入れておく
		SpriteSubmitDesc _glyphDesc = {};
		_glyphDesc.texHandle = _pFont->GetAtlasTextureHandle();
		_glyphDesc.rotationDeg = a_desc.rotationDeg;
		_glyphDesc.Zlayer = a_desc.Zlayer;
		_glyphDesc.color = a_desc.color;
		_glyphDesc.pivot = { 0.0f, 0.0f };		// ずれで位置を決めているのでピボットは左上固定
		_glyphDesc.curvature = a_desc.curvature;
		_glyphDesc.pClipRect = a_desc.pClipRect;
		_glyphDesc.postEffectFlags = a_desc.postEffectFlags;
		_glyphDesc.effect = a_desc.effect;

		for (size_t _lineIndex = 0; _lineIndex < _lines.size(); ++_lineIndex)
		{
			const auto& _line = _lines[_lineIndex];

			// 行揃え : ブロック幅に対して行を寄せる
			float _lineStart = 0.0f;
			switch (a_desc.textAlign)
			{
			case ETextAlign::Center: _lineStart = (_blockWidth - _lineWidthVec[_lineIndex]) * 0.5f; break;
			case ETextAlign::Right:  _lineStart = (_blockWidth - _lineWidthVec[_lineIndex]);        break;
			case ETextAlign::Left:
			default: break;
			}

			// ベースラインは行の上端から ascent ぶん下
			const float _baselineY = _lineHeight * static_cast<float>(_lineIndex) + _ascent;

			float _penX = _lineStart;
			uint32_t _prev = 0;

			for (const uint32_t _codePoint : _line)
			{
				const Resource::Glyph* _pGlyph = _pFont->RequestGlyph(_codePoint);
				if (_pGlyph == nullptr) continue;

				if (_prev != 0) _penX += _pFont->GetKerning(_prev, _codePoint);

				if (!_pGlyph->IsEmpty())
				{
					// フォント基準サイズでの位置を出してから、まとめて縮小する
					const Math::Vector2 _localTopLeft = {
						_blockTopLeft.x + (_penX + _pGlyph->xOffset) * _fontScale,
						_blockTopLeft.y + (_baselineY + _pGlyph->yOffset) * _fontScale
					};
					const Math::Vector2 _glyphSize = {
						static_cast<float>(_pGlyph->width) * _fontScale,
						static_cast<float>(_pGlyph->height) * _fontScale
					};

					_glyphDesc.pixelPos = a_desc.pixelPos + RotateDeg(_localTopLeft, a_desc.rotationDeg);
					_glyphDesc.pixelSize = _glyphSize;
					_glyphDesc.uvOffset = {
						static_cast<float>(_pGlyph->x) / _atlasSize,
						static_cast<float>(_pGlyph->y) / _atlasSize
					};
					_glyphDesc.uvScale = {
						static_cast<float>(_pGlyph->width) / _atlasSize,
						static_cast<float>(_pGlyph->height) / _atlasSize
					};

					// この文字の中心が、弧の頂点からどれだけずれているか(回転前の px)
					_glyphDesc.curveOffsetX = a_desc.curveOffsetX + _localTopLeft.x + _glyphSize.x * 0.5f;
					_glyphDesc.curveOffsetY = a_desc.curveOffsetY + _localTopLeft.y + _glyphSize.y * 0.5f;

					SubmitUI(_glyphDesc);
				}

				_penX += _pGlyph->xAdvance + _charSpacingInFontUnit;
				_prev = _codePoint;
			}
		}
	}

	//------------------------------------------------------------------------------------------
	// アニメーションするモデルの BLAS と頂点領域を用意する
	//
	// 要求はワールドごとに積まれる(AnimationModelStartSystem など)ので、ワールドを受け取る。
	// 以前は SceneManager の一番上のワールドだけを見ていたため、
	// 下に重なったシーンやエフェクトエディターのワールドの要求を取りこぼしていた。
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
	// 以前は見つからないと null を参照していた(ログを切ったビルドでは ERRLOG が消えるので素通りする)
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

	// シェーディングモデルはもう引かない。
	// 以前はここで解決できないと描画コマンドごと捨てていたので、
	// シェーディングモデルを持たないマテリアルは何も描かれなかった
	bool DrawSubmitter::FetchDrawResources(
		const Resource::Model& a_model,
		const Resource::MaterialRenderCache& a_materials,
		const Resource::ModelDrawCommand& a_cmd,
		const Resource::Mesh*& a_pOutMesh,
		const Resource::ResolvedMaterial*& a_pOutMaterial)
	{
		// メッシュ(モデルの中)
		a_pOutMesh = a_model.GetMesh(a_cmd.meshIndex);
		if (!a_pOutMesh) return false;

		// マテリアル : 枠の番号で、引き終わった値を引く
		if (!a_cmd.materialIndex.IsValid() || a_cmd.materialIndex.value >= a_materials.materials.size()) return false;
		a_pOutMaterial = &a_materials.materials[a_cmd.materialIndex.value];

		return true;
	}

	//------------------------------------------------------------------------------------------
	// モデルのマテリアルを描画用に用意する
	//
	// 引き終わった値(テクスチャの SRV 番号まで)はモデルが覚えている。
	// 作り直すのは次のときだけ。どちらもモデル1体ぶんで、描く個体の数には比例しない。
	//   ・マテリアルの値が変わった(エディターで編集した : Model::NotifyMaterialChanged)
	//   ・まだ届いていないテクスチャがある(非同期の読み込み中)。届くまでフレームごとに確かめる
	// 描画リストへは、同じフレームに同じモデルを何体描いても最初の1回だけ積む
	//------------------------------------------------------------------------------------------
	const Resource::MaterialRenderCache& DrawSubmitter::PrepareModelMaterials(const Resource::Model& a_model, uint32_t& a_outOffset)
	{
		Resource::MaterialRenderCache& _cache = a_model.RefMaterialRenderCache();
		const uint64_t _frameSerial = m_pDrawLists->GetFrameSerial();

		// このフレームにもう積んである
		if (_cache.pushedFrameSerial == _frameSerial)
		{
			a_outOffset = _cache.pushedOffset;
			return _cache;
		}

		// 作り直しが要るか
		const bool _isStale =
			!_cache.isComplete ||
			_cache.builtMaterialRevision != a_model.GetMaterialRevision() ||
			_cache.materials.size() != a_model.GetMaterialCount();

		if (_isStale)
		{
			_cache.materials.resize(a_model.GetMaterialCount());
			_cache.isComplete = true;

			for (size_t _i = 0; _i < _cache.materials.size(); ++_i)
			{
				Resource::ResolvedMaterial& _out = _cache.materials[_i];
				const Resource::Material* _pMaterial = a_model.GetMaterial(Resource::MaterialIndex(static_cast<uint16_t>(_i)));
				if (!_pMaterial)
				{
					_out = {};
					continue;
				}

				const Resource::MaterialRenderData& _rd = _pMaterial->GetRenderData();
				_out.baseColor = _rd.baseColor;
				_out.emissive = _rd.emissive;
				_out.metallic = _rd.metallic;
				_out.roughness = _rd.roughness;
				_out.alphaMode = _rd.alphaMode;
				_out.permutationFlags = _rd.permutationFlags;

				for (size_t _t = 0; _t < _out.textureSRVIndices.size(); ++_t)
				{
					const Handle<Resource::Texture>& _texHandle = _rd.textures[_t];
					_out.textureSRVIndices[_t] = GetSRVIndexFromTextureHandle(_texHandle);

					// 指しているのにまだ引けないテクスチャは、届くまで待つ(次のフレームでもう一度引く)
					if (_texHandle.IsValid() && _out.textureSRVIndices[_t] < 0) _cache.isComplete = false;
				}
			}
			_cache.builtMaterialRevision = a_model.GetMaterialRevision();
		}

		// このフレームの描画リストへ積む(続けて積むので、先頭からの番号がマテリアルの番号になる)
		uint32_t _offset = 0;
		for (size_t _i = 0; _i < _cache.materials.size(); ++_i)
		{
			const UINT _index = m_pDrawLists->AddMeshMaterial(ToMeshMaterial(_cache.materials[_i]));
			if (_i == 0) _offset = _index;
		}

		_cache.pushedFrameSerial = _frameSerial;
		_cache.pushedOffset = _offset;
		a_outOffset = _offset;
		return _cache;
	}

	//------------------------------------------------------------------------------------------
	// 描画コマンドのキャッシュを用意する
	//
	// 描画コマンドごとに、メッシュシェーダーが引く位置・ノードの行列・PSO の印・どちらのキューか、
	// パスごとに PSO の番号とソートキーを覚えておく。作り直すのは次のときだけ。
	//   ・モデルの中身が変わった(版)・マテリアルの値が変わった(透明モードと PSO の印が変わりうる)
	//   ・パスの一覧が変わった(組み直し・カメラの増減。パス番号と PSO が変わる)
	//   ・まだ作れない PSO がある(シェーダーの読み込み中)。そろうまでフレームごとに1回作り直す
	// a_materials は同じフレームの PrepareModelMaterials の戻り値(透明モードと印を読む)
	//------------------------------------------------------------------------------------------
	const Resource::DrawCommandCache& DrawSubmitter::PrepareDrawCommandCache(
		const Resource::Model& a_model,
		const Handle<Resource::Model>& a_modelHandle,
		const Resource::MaterialRenderCache& a_materials)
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

		for (size_t _cmdIndex = 0; _cmdIndex < _drawCmdVec.size(); ++_cmdIndex)
		{
			const auto& _cmd = _drawCmdVec[_cmdIndex];
			Resource::DrawCommandRenderCache& _out = _cache.commands[_cmdIndex];

			// メッシュとマテリアル(引けなければこのコマンドは描かない)
			const Resource::Mesh* _pMesh = a_model.GetMesh(_cmd.meshIndex);
			if (!_pMesh || !_pMesh->HasMeshShaderData() || !_pMesh->HasRtData()) continue;
			if (!_cmd.materialIndex.IsValid() || _cmd.materialIndex.value >= a_materials.materials.size()) continue;
			if (_cmd.nodeIndex >= _nodeVec.size()) continue;

			const auto& _msData = _pMesh->GetMeshShaderData();
			if (_cmd.subIdx >= _msData.subsetMeshlets.size()) continue;
			const auto& _subsetMeshlet = _msData.subsetMeshlets[_cmd.subIdx];
			const Resource::ResolvedMaterial& _material = a_materials.materials[_cmd.materialIndex.value];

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

	MeshMaterial DrawSubmitter::ToMeshMaterial(const Resource::ResolvedMaterial& a_material)
	{
		MeshMaterial _meshMaterial = {};
		_meshMaterial.baseColor = a_material.baseColor;
		_meshMaterial.emissive = a_material.emissive;
		_meshMaterial.emissiveAdd = Math::Vector3(0.0f, 0.0f, 0.0f);	// 自己発光は個体ごと(インスタンスデータ)
		_meshMaterial.metallic = a_material.metallic;
		_meshMaterial.roughness = a_material.roughness;
		_meshMaterial.albedoIndex = a_material.textureSRVIndices[Resource::StandardPBR::BASE_COLOR_TEX];
		_meshMaterial.metaRoughnessIndex = a_material.textureSRVIndices[Resource::StandardPBR::META_ROUGH_TEX];
		_meshMaterial.emissiveIndex = a_material.textureSRVIndices[Resource::StandardPBR::EMISSIVE_TEX];
		_meshMaterial.normalIndex = a_material.textureSRVIndices[Resource::StandardPBR::NORMAL_TEX];
		return _meshMaterial;
	}

	void DrawSubmitter::RegisterDrawCommandToPasses(
		const Handle<Resource::Model>& a_modelHandle,
		const Resource::ModelDrawCommand& a_cmd,
		const Resource::Mesh* a_pMesh,
		const Resource::ResolvedMaterial& a_material,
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
		const EGeometryQueue _queue = (a_material.alphaMode == Resource::EAlpha::Blend)
			? EGeometryQueue::Transparent
			: EGeometryQueue::Opaque;
		RegisterDrawCommandToPasses(
			_queue, a_modelHandle, a_cmd, a_pMesh, a_material, a_materialOffset,
			a_mat, a_prevMat, a_isAnimation, a_animatedVertexStart, 
			a_albedoScale, a_emissiveScale, a_emissiveAdd, a_psoKey,
			a_lodStart, a_lodCount, a_fade
		);
	}

	void DrawSubmitter::RegisterDrawCommandToPasses(const EGeometryQueue& a_eGeoQue, const Handle<Resource::Model>& a_modelHandle, const Resource::ModelDrawCommand& a_cmd, const Resource::Mesh* a_pMesh, const Resource::ResolvedMaterial& /*a_material*/, uint32_t a_materialOffset, const Math::Matrix& a_mat, const Math::Matrix& a_prevMat, bool a_isAnimation, uint32_t a_animatedVertexStart, const Math::Color& a_albedoScale, const Math::Vector3& a_emissiveScale, const Math::Vector3& a_emissiveAdd, PSOKey a_psoKey, uint32_t a_lodStart, uint32_t a_lodCount, float a_fade)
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
		// 完全に見えているもの(1)は今までと同じ PSO のまま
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
		// マテリアルはモデルごとに積んである(PrepareModelMaterials)ので、ここでは位置を指すだけ。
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

	void DrawSubmitter::PushUIData(uint32_t a_texIndex, uint32_t a_noiseTexIndex, const SpriteSubmitDesc& a_desc)
	{
		// スクリーン解像度(px)
		const float _w = static_cast<float>(m_renderWidth);
		const float _h = static_cast<float>(m_renderHeight);
		if (_w <= 0.0f || _h <= 0.0f) return;

		// 回転(度→ラジアン)。回転はピクセル空間(等方)で行い、そのあとNDCへ変換する。
		// こうしないと、NDC空間(x,yで縮尺が違う)で回転させたときに斜めで画像が歪む。
		const float _rad = DirectX::XMConvertToRadians(a_desc.rotationDeg);
		const float _cos = std::cos(_rad);
		const float _sin = std::sin(_rad);

		// 半サイズ(px)と、ピボット(正規化[0,1])からクアッド中心までのオフセット(px)。
		// (0.5 - pivot) * size がクアッド中心のピボットからのずれ。
		const Math::Vector2 _halfPx = { a_desc.pixelSize.x * 0.5f, a_desc.pixelSize.y * 0.5f };
		const Math::Vector2 _pivotOffPx = {
			(0.5f - a_desc.pivot.x) * a_desc.pixelSize.x,
			(0.5f - a_desc.pivot.y) * a_desc.pixelSize.y
		};

		// クアッド頂点 q∈[-1,1] に対し、ピクセル空間での最終座標は
		//   finalPx = centerPx + q.x*axisXpx + q.y*axisYpx
		// 回転はピボットを中心に行うので、centerPx = ピボット位置 + R*ピボットオフセット。
		//
		// ベースクアッドのUVは q.x=+1 がテクスチャ右、q.y=+1 がテクスチャ上(v=0)。
		// よって未回転時、ローカル+Xは画面右(+pixelX)、ローカル+Yは画面上(-pixelY)を向く。
		// この基底(+X=右, +Y=上)を回転行列 R(θ) で回す。
		//   axisXpx = R*( halfX,      0) = ( halfX*cos, halfX*sin)
		//   axisYpx = R*(     0, -halfY) = ( halfY*sin,-halfY*cos)
		const Math::Vector2 _centerPx = {
			a_desc.pixelPos.x + (_pivotOffPx.x * _cos - _pivotOffPx.y * _sin),
			a_desc.pixelPos.y + (_pivotOffPx.x * _sin + _pivotOffPx.y * _cos)
		};
		const Math::Vector2 _axisXpx = { _halfPx.x * _cos,  _halfPx.x * _sin };
		const Math::Vector2 _axisYpx = { _halfPx.y * _sin, -_halfPx.y * _cos };

		// ピクセル(左上原点/Y下向き) → NDC(中心原点/Y上向き)。
		// 点は原点シフトあり、方向ベクトルはスケールのみ(Yは符号反転)。
		UIData _data = {};
		_data.pos   = { _centerPx.x / _w * 2.0f - 1.0f, 1.0f - _centerPx.y / _h * 2.0f };
		_data.axisX = { _axisXpx.x * 2.0f / _w, -_axisXpx.y * 2.0f / _h };
		_data.axisY = { _axisYpx.x * 2.0f / _w, -_axisYpx.y * 2.0f / _h };
		_data.uvOffset = a_desc.uvOffset;
		_data.uvScale = a_desc.uvScale;
		_data.color = Math::DX::ToVector4(a_desc.color);
		_data.layer = a_desc.Zlayer;
		_data.texIndex = a_texIndex;
		// 湾曲。
		// 曲げは「弧の頂点からのずれ(px)」で決まるので、シェーダーが px へ戻せるように
		// このクアッドの実寸(半分の大きさ)も一緒に送る。
		// NDCの基底(axisX/axisY)からは画面解像度なしにpxを復元できないため
		_data.curvature = a_desc.curvature;
		_data.curveOffsetX = a_desc.curveOffsetX;
		_data.curveOffsetY = a_desc.curveOffsetY;
		_data.curveHalfWidth = _halfPx.x;
		_data.curveHalfHeight = _halfPx.y;

		// 切り抜き。点と同じくピクセル → NDC へ直す。
		// Y は上下が入れ替わるので、ピクセルの下端(max.y)が NDC の下端(minY)になる
		if (a_desc.pClipRect)
		{
			_data.clipRect = {
				a_desc.pClipRect->min.x / _w * 2.0f - 1.0f,
				1.0f - a_desc.pClipRect->max.y / _h * 2.0f,
				a_desc.pClipRect->max.x / _w * 2.0f - 1.0f,
				1.0f - a_desc.pClipRect->min.y / _h * 2.0f
			};
		}

		_data.postEffectFlags = a_desc.postEffectFlags;

		//--------------------------------------------------------------
		// 効果(UIマテリアル)
		//
		// ノイズの座標は NDC で渡す。原点は点なので原点シフトあり、
		// 1px あたりの量は方向なので Y の向きだけ反転する(ピクセルは下向き、NDC は上向き)。
		//   noiseUV = (ndc - originNdc) * noiseUVPerNdc
		//           = (px - originPx) / noisePixel
		//--------------------------------------------------------------
		const UIEffectDesc& _effect = a_desc.effect;
		_data.effectType = _effect.effect;
		if (_effect.effect != static_cast<uint32_t>(EUIEffect::None))
		{
			_data.noiseTexIndex = a_noiseTexIndex;
			_data.effectProgress = _effect.progress;
			_data.effectOriginNdc = {
				_effect.originPixel.x / _w * 2.0f - 1.0f,
				1.0f - _effect.originPixel.y / _h * 2.0f
			};

			const float _noisePixel = std::max(_effect.noisePixel, 1.0f);
			_data.noiseUVPerNdc = {
				 (_w * 0.5f) / _noisePixel,
				-(_h * 0.5f) / _noisePixel
			};

			_data.edgeColor = Math::DX::ToVector4(_effect.edgeColor);
			_data.edgeWidth = _effect.edgeWidth;
		}

		m_pDrawLists->AddUI(_data);
	}
}
