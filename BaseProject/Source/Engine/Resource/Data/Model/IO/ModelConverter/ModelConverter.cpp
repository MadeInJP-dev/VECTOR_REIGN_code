#include "ModelConverter.h"
#include "Engine/Resource/Manager/ResourceManager/ResourceManager.h"
#include "Engine/Resource/Manager/AssetDatabase/AssetDatabase.h"
#include "Engine/Resource/Data/Model/IO/ModelIO.h"
#include "Engine/Resource/Data/Texture/IO/TextureIO.h"

namespace Engine::Resource::Converter
{
	namespace
	{
		// 中間素材の頂点をエンジン側の頂点形式へ詰め替える
		std::vector<Engine::Resource::MeshVertexFloat> ConvertVertices(const Parse::RawMesh& a_srcMesh)
		{
			std::vector<Engine::Resource::MeshVertexFloat> _vertices = {};
			_vertices.resize(a_srcMesh.vertices.size());

			for (size_t _j = 0; _j < a_srcMesh.vertices.size(); ++_j)
			{
				const auto& _srcVertex = a_srcMesh.vertices[_j];
				Engine::Resource::MeshVertexFloat _dstVertex = {};

				unsigned int _srcColor = _srcVertex.color;
				float r = static_cast<float>((_srcColor >> 24) & 0xFF) / 255.0f;
				float g = static_cast<float>((_srcColor >> 16) & 0xFF) / 255.0f;
				float b = static_cast<float>((_srcColor >> 8) & 0xFF) / 255.0f;
				float a = static_cast<float>((_srcColor >> 0) & 0xFF) / 255.0f;
				_dstVertex.color = Math::Color(r, g, b, a);

				_dstVertex.normal = _srcVertex.normal;
				_dstVertex.pos = _srcVertex.pos;
				_dstVertex.tangent = _srcVertex.tangent;
				_dstVertex.uv = _srcVertex.uv;

				_dstVertex.skinIndexList = _srcVertex.skinIndexList;
				_dstVertex.skinWeightList = _srcVertex.skinWeightList;

				_vertices[_j] = _dstVertex;
			}

			return _vertices;
		}

		void ConvertNodes(
			const ResourceBuildContext& a_ctx,
			ModelData& a_destModel,
			const Parse::RawModel& a_rawModel
		)
		{
			//=================================================
			// メッシュ作成
			// 中間素材のメッシュ配列とMeshVecは1対1で対応させる
			//=================================================
			a_destModel.MeshVec.resize(a_rawModel.meshes.size());
			for (size_t _meshIdx = 0; _meshIdx < a_rawModel.meshes.size(); ++_meshIdx)
			{
				const auto& _srcMesh = a_rawModel.meshes[_meshIdx];

				// 頂点配列の詰め替え
				auto _vertices = ConvertVertices(_srcMesh);

				// メッシュ作成 : GPU命令はコンテキストのコマンドリストへ積まれるだけ
				a_destModel.MeshVec[_meshIdx].CreateFloat(
					a_ctx,
					_vertices,
					_srcMesh.faces,
					_srcMesh.subsets,
					_srcMesh.isSkinMesh
				);
			}

			//=================================================
			// ノード作成
			//=================================================
			a_destModel.originalNodes.resize(a_rawModel.nodes.size());		// ノード配列確保
			for (UINT _i = 0; _i < static_cast<UINT>(a_rawModel.nodes.size()); ++_i)
			{
				// ノード情報
				const Parse::RawNode& _srcNode = a_rawModel.nodes[_i];			// 入力元
				Engine::Resource::Node& _dstNode = a_destModel.originalNodes[_i];	// 出力先

				// メッシュを持つノードなら参照を張る
				if (_srcNode.HasMesh())
				{
					// メッシュノードリストにインデックス登録
					a_destModel.meshNodeIndices.push_back(_i);
					_dstNode.meshIndices.push_back(_srcNode.meshIndex);
					_dstNode.isSkinMesh = a_rawModel.meshes[_srcNode.meshIndex].isSkinMesh;	// スキンメッシュ持ちかどうか
				}

				// ノード情報セット
				_dstNode.name = _srcNode.name;										// ノード名
				_dstNode.localTransform = _srcNode.localTransform;					// ローカル行列
				_dstNode.worldTransform = _srcNode.worldTransform;					// ワールド行列
				_dstNode.boneInverseWorldMatrix = _srcNode.inverseBindMatrix;		// ボーンのオフセット行列

				_dstNode.parent = _srcNode.parent;									// 親インデックス
				_dstNode.children = _srcNode.children;								// 子供リスト

				_dstNode.boneIndex = _srcNode.boneNodeIndex;						// ボーンインデックス

				// 当たり判定用ノードの検索
				if (_dstNode.name.find("COL") != std::string::npos)
				{
					// 判定用ノードに割り当て
					a_destModel.collisionMeshNodeIndices.push_back(_i);
				}
				else
				{
					// 描画用ノードに割り当て
					a_destModel.drawMeshNodeIndices.push_back(_i);
				}
			}

			//=================================================
			// ルートノード・ボーンノードリスト作成
			//=================================================
			for (UINT _nodeIdx = 0; _nodeIdx < a_rawModel.nodes.size(); ++_nodeIdx)
			{
				// ルートノードの登録
				if (a_rawModel.nodes[_nodeIdx].parent == -1)
				{
					a_destModel.rootNodeIndices.push_back(_nodeIdx);
				}
				// ボーンノードの登録
				int _boneIdx = a_rawModel.nodes[_nodeIdx].boneNodeIndex;		// ボーンインデックス取得
				if (_boneIdx >= 0)
				{
					// ボーンノードリストのサイズ確保
					if (_boneIdx >= static_cast<int>(a_destModel.boneNodeIndices.size()))
					{
						a_destModel.boneNodeIndices.resize(_boneIdx + 1);
					}

					// 登録
					a_destModel.boneNodeIndices[_boneIdx] = _nodeIdx;
				}
			}

			// 当たり判定用ノードがなければ、a_dst.drawMeshNodeと同じ割り当てを行う。
			//
			// 判定の形状は、物理空間(Physics::PhysicsWorld)がここで決めた判定ノードの
			// メッシュの頂点と面から作る。判定専用のデータはメッシュに持たせない
			// (以前は頂点と面を複製した CollisionMesh を作っていた)
			if (a_destModel.collisionMeshNodeIndices.size() == 0)
			{
				a_destModel.collisionMeshNodeIndices = a_destModel.drawMeshNodeIndices;
			}
		}

		/// <summary>
		/// マテリアルのコンバート
		/// </summary>
		/// <param name="a_ctx">ビルドコンテキスト</param>
		/// <param name="a_dstModel">出力モデル</param>
		/// <param name="a_srcModel">入力モデル : 加工済みの中間素材</param>
		/// <param name="a_fileDir">モデルのディレクトリパス</param>
		void ConvertMaterial(
			const ResourceBuildContext& a_ctx,
			ModelData& a_dstModel,
			const Parse::RawModel& a_srcModel,
			const std::string& a_fileDir
		)
		{
			//=================================================
			// マテリアル作成
			//=================================================

			// テクスチャの GUID を引く先
			ENGINE_ERRLOG(a_ctx.pResourceManager, "ResourceBuildContext.pResourceManager が空です");
			auto& _assetDB = a_ctx.pAssetDatabase ? *a_ctx.pAssetDatabase : a_ctx.pResourceManager->RefAssetDatabase();

			// マテリアル配列を受け取れるサイズのメモリを確保
			a_dstModel.MaterialVec.resize(a_srcModel.materials.size());

			for (UINT _i = 0; _i < a_dstModel.MaterialVec.size(); ++_i)
			{
				// マテリアル情報
				a_dstModel.MaterialVec[_i] = {};
				const Parse::RawMaterial& _srcMaterial = a_srcModel.materials[_i];					// 入力元
				Engine::Resource::Material& _dstMaterial = a_dstModel.MaterialVec[_i];				// 出力先

				// マテリアル情報コピー
				_dstMaterial.name = _srcMaterial.name;									// マテリアル名

				// アルファ
				if (_srcMaterial.alphaMode == "OPAQUE")
				{
					_dstMaterial.alphaMode = Engine::Resource::EAlpha::Opaque;
				}
				else if (_srcMaterial.alphaMode == "MASK")
				{
					_dstMaterial.alphaMode = Engine::Resource::EAlpha::Mask;
				}
				else if (_srcMaterial.alphaMode == "BLEND")
				{
					_dstMaterial.alphaMode = Engine::Resource::EAlpha::Blend;
				}

				// 材質データ(StandardPBR の並び)
				const Math::Color& _baseColor = _srcMaterial.baseColorFactor;
				const Math::Vector3& _emissive = _srcMaterial.emissiveFactor;
				_dstMaterial.SetValue(StandardPBR::BASE_COLOR, { _baseColor.r, _baseColor.g, _baseColor.b, _baseColor.a });
				_dstMaterial.SetValue(StandardPBR::METALLIC, { _srcMaterial.metallicFactor, 0.0f, 0.0f, 0.0f });
				_dstMaterial.SetValue(StandardPBR::ROUGHNESS, { _srcMaterial.roughnessFactor, 0.0f, 0.0f, 0.0f });
				_dstMaterial.SetValue(StandardPBR::EMISSIVE, { _emissive.x, _emissive.y, _emissive.z, 0.0f });

				// テクスチャ : モデルのフォルダからの相対パスで GUID を引き、実体を引いて描画用の値を作る
				_dstMaterial.SetTextureGUID(StandardPBR::BASE_COLOR_TEX, _assetDB.GetGUIDFromFilePath(a_fileDir + _srcMaterial.baseColorTexName));
				_dstMaterial.SetTextureGUID(StandardPBR::META_ROUGH_TEX, _assetDB.GetGUIDFromFilePath(a_fileDir + _srcMaterial.metallicRoughnessTexName));
				_dstMaterial.SetTextureGUID(StandardPBR::EMISSIVE_TEX, _assetDB.GetGUIDFromFilePath(a_fileDir + _srcMaterial.emissiveTexName));
				_dstMaterial.SetTextureGUID(StandardPBR::NORMAL_TEX, _assetDB.GetGUIDFromFilePath(a_fileDir + _srcMaterial.normalTexName));
				_dstMaterial.ResolveReferences(a_ctx);
			}
		}

		void ConvertAnimation(ModelData& a_dstModel,const Parse::RawModel& a_srcModel)
		{
			a_dstModel.AnimationVec.resize(a_srcModel.animations.size());		// アニメーション配列確保

			for (UINT _i = 0; _i < a_dstModel.AnimationVec.size(); ++_i)
			{
				const auto& _srcAnimation = a_srcModel.animations[_i];	// 元データ

				a_dstModel.AnimationVec[_i] = {};
				Engine::Resource::AnimationData& _dstAnimation = a_dstModel.AnimationVec[_i];							// 出力先

				// アニメーション情報コピー
				_dstAnimation.name = _srcAnimation.name;									// 名前
				_dstAnimation.maxLength = _srcAnimation.maxLength;							// アニメーションの長さ

				_dstAnimation.nodes.resize(_srcAnimation.animationNodes.size());				// ノード配列確保
				for (UINT _nIdx = 0; _nIdx < _dstAnimation.nodes.size(); ++_nIdx)
				{
					const auto& _srcNode = _srcAnimation.animationNodes[_nIdx];	// 元データ
					Engine::Resource::AnimationNode& _dstAnimaNode = _dstAnimation.nodes[_nIdx];						// 出力先
					// ノード情報コピー
					_dstAnimaNode.nodeOffset = _srcNode.nodeOffset;					// 対象ノードのオフセット
					_dstAnimaNode.translations = _srcNode.translations;				// 座標キーリスト
					_dstAnimaNode.rotations = _srcNode.rotations;					// 回転キーリスト
					_dstAnimaNode.scales = _srcNode.scales;							// 拡縮キーリスト
				}

			}
		}
	}

	ModelData Engine::Resource::Converter::ModelConverter::ConvertModelData(
		const ResourceBuildContext& a_ctx,
		const std::string& a_filePath,
		const Parse::RawModel& a_rawModel
	)
	{
		// 出力データ
		ModelData _modelData = {};
		auto _fileDir = Core::File::GetDirFromPath(a_filePath);

		ConvertNodes(a_ctx,_modelData,a_rawModel);
		ConvertMaterial(a_ctx,_modelData,a_rawModel,_fileDir);
		ConvertAnimation(_modelData,a_rawModel);

		return _modelData;
	}
	bool ModelConverter::ConvertModelDataToBinary(ResourceManager& a_resourceManager, const std::string& a_filePath)
	{
		ENGINE_LOG("モデルのconvert開始 : %s",a_filePath.c_str());
		auto _guid = a_resourceManager.RefAssetDatabase().GetGUIDFromFilePath(a_filePath);
		return ConvertModelDataToBinary(a_resourceManager, _guid);
	}
	bool ModelConverter::ConvertModelDataToBinary(ResourceManager& a_resourceManager, const Core::GUID& a_guid)
	{
		auto _refHandle = a_resourceManager.LoadImmediate<Model>(a_guid);
		return ConvertModelDataToBinary(a_resourceManager, _refHandle);
	}
	bool ModelConverter::ConvertModelDataToBinary(ResourceManager& a_resourceManager, const Handle<Model>& a_modelHandle)
	{
		// モデル取得(書き出しは中身を Archive に通すので、書き換えられる形で引く)
		auto* _pModel = a_resourceManager.Ref(a_modelHandle);
		if (!_pModel)
		{
			ENGINE_LOG("コンバート対象のモデル取得に失敗");
			return false;
		}

		// 中のマテリアルが指すテクスチャを DDS にする
		for (size_t _i = 0; _i < _pModel->GetMaterialCount(); ++_i)
		{
			const auto* _pMaterial = _pModel->GetMaterial(MaterialIndex(static_cast<uint16_t>(_i)));
			if (!_pMaterial) continue;

			for (const auto& _texture : _pMaterial->GetTextures())
			{
				ConvertTexture(a_resourceManager, _texture.guid);
			}
		}

		// モデル(中身ごと)の書き出し
		const auto _guid = a_resourceManager.GetCache(a_modelHandle);
		const auto _filePath = a_resourceManager.RefAssetDatabase().GetFilePathFromGUID(_guid);
		return ModelIO::Write(_filePath, *_pModel);
	}
	bool ModelConverter::SaveModelAsset(ResourceManager& a_resourceManager, const Core::GUID& a_guid)
	{
		auto _handle = a_resourceManager.GetCache<Model>(a_guid);
		auto* _pModel = a_resourceManager.Ref(_handle);
		if (!_pModel)
		{
			ENGINE_LOG("保存対象のモデル取得に失敗");
			return false;
		}

		// 中身はモデルのファイルに入っているので、gltf から読んだものもそのまま書けばよい
		const auto _filePath = a_resourceManager.RefAssetDatabase().GetFilePathFromGUID(a_guid);
		return ModelIO::Write(_filePath, *_pModel);
	}
	void ModelConverter::ConvertTexture(ResourceManager& a_resourceManager, const Core::GUID& a_guid)
	{
		if (!a_guid.IsValid()) return;

		// 単色の既定テクスチャなど、ファイルを持たないものは変換しない
		const auto _path = a_resourceManager.RefAssetDatabase().GetFilePathFromGUID(a_guid);
		if (_path.empty()) return;

		TextureIO::ConvertToDDS(_path);
	}
}