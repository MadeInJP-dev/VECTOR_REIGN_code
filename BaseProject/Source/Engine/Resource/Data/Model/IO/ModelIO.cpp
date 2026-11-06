#include "ModelIO.h"
#include "Engine/Resource/Manager/ResourceManager/ResourceManager.h"
#include "Engine/Resource/Manager/AssetDatabase/AssetDatabase.h"

#include "ModelConverter/ModelConverter.h"

#include "Parser/tinyGLTF/tinyGLTF.h"
#include "Processor/ModelProcessor.h"

#include "../../../Common/ScopedResourceBuild.h"

namespace Engine::Resource::ModelIO
{
	namespace
	{
		// 種別の拡張子の残り(.obmdl / .ojmdl)
		constexpr const char* EXTENSION = "mdl";

		// ファイルの形式の印 : サブアセットを中に持つ形になってから書くようにした
		constexpr uint32_t FORMAT_ID = 0x324C444D;	// "MDL2"

		// このスレッドで LOD モデルを読んでいる深さ。
		// LOD として読まれているモデルは、自分の LOD を読まない。
		// LOD を持てるのは LOD0 だけで、読むのを1段で止めておけば、
		// LOD 同士を指し合っていても同じモデルの読み終わりを自分で待つことが無い
		thread_local int t_lodLoadDepth = 0;

		//==================================================================================
		// 中身の置き場
		//
		// 読むときは実体をここへ作り、書くときはリソースマネージャーの実体を指す。
		// Archive は読み書きで同じ関数を通すので、どちらも「ポインタの並び」で渡す
		//==================================================================================
		struct SubAssets
		{
			std::vector<Material*>		materials;
			std::vector<Mesh*>			meshes;
			std::vector<AnimationData*>	animations;

			// 読むときの実体(書くときは空)
			std::vector<Material>		ownedMaterials;
			std::vector<Mesh>			ownedMeshes;
			std::vector<AnimationData>	ownedAnimations;
		};

		/// <summary>
		/// 読むときに、中身の実体を数だけ作ってポインタの並びを張る
		/// </summary>
		/// <typeparam name="T">中身の型</typeparam>
		/// <param name="a_count">数</param>
		/// <param name="a_owned">実体の置き場</param>
		/// <param name="a_ptrs">ポインタの並び</param>
		template<typename T>
		void PrepareOwned(size_t a_count, std::vector<T>& a_owned, std::vector<T*>& a_ptrs)
		{
			a_owned.clear();
			a_owned.resize(a_count);
			a_ptrs.resize(a_count);
			for (size_t _i = 0; _i < a_count; ++_i) a_ptrs[_i] = &a_owned[_i];
		}

		//==================================================================================
		// .mdl の読み書き(新しい形)
		//
		// a_isFull が偽(目録)のときは、メッシュとアニメーションのキーを書かない。
		// 読むのはいつも全部入り(.obmdl)
		//==================================================================================
		/// <summary>
		/// モデルのファイルを読み書きする
		/// </summary>
		/// <param name="a_ar">アーカイブ</param>
		/// <param name="a_asset">モデルの資産データ</param>
		/// <param name="a_option">追加設定</param>
		/// <param name="a_sub">中身</param>
		/// <param name="a_isFull">全部入りで書くか(偽なら目録)</param>
		/// <returns>読み込みで形式の印が合わなかったら false(古い形)</returns>
		bool ArchiveModelFile(
			Persistence::Archive& a_ar,
			ModelAssetData& a_asset,
			std::optional<ModelOptionData>& a_option,
			SubAssets& a_sub,
			bool a_isFull)
		{
			uint32_t _format = a_ar.IsSaving() ? FORMAT_ID : 0;
			a_ar.Field("Format", _format);
			if (a_ar.IsLoading() && _format != FORMAT_ID) return false;

			a_ar.StringField("ModelName", a_asset.name);

			// ---- マテリアル(番号つき) ----
			size_t _materialCount = a_sub.materials.size();
			if (a_ar.BeginArray("Materials", _materialCount))
			{
				if (a_ar.IsLoading())
				{
					PrepareOwned(_materialCount, a_sub.ownedMaterials, a_sub.materials);
					a_asset.materialIDs.resize(_materialCount);
				}
				for (size_t _i = 0; _i < _materialCount; ++_i)
				{
					if (!a_ar.BeginObject(_i)) continue;
					a_ar.Field("ID", a_asset.materialIDs[_i]);
					{
						Persistence::ArchiveSection _section(a_ar, "Material");
						a_sub.materials[_i]->Archive(a_ar);
					}
					a_ar.EndObject();
				}
				a_ar.EndArray();
			}

			// ---- メッシュ(目録では数だけ) ----
			size_t _meshCount = a_sub.meshes.size();
			if (a_isFull)
			{
				if (a_ar.BeginArray("Meshes", _meshCount))
				{
					if (a_ar.IsLoading()) PrepareOwned(_meshCount, a_sub.ownedMeshes, a_sub.meshes);
					for (size_t _i = 0; _i < _meshCount; ++_i)
					{
						if (!a_ar.BeginObject(_i)) continue;
						{
							Persistence::ArchiveSection _section(a_ar, "Mesh");
							a_sub.meshes[_i]->Archive(a_ar);
						}
						a_ar.EndObject();
					}
					a_ar.EndArray();
				}
			}
			else
			{
				a_ar.Field("MeshCount", _meshCount);
			}

			// ---- アニメーション(番号つき。目録では番号と名前だけ) ----
			size_t _animationCount = a_sub.animations.size();
			if (a_ar.BeginArray("Animations", _animationCount))
			{
				if (a_ar.IsLoading())
				{
					PrepareOwned(_animationCount, a_sub.ownedAnimations, a_sub.animations);
					a_asset.animationIDs.resize(_animationCount);
				}
				for (size_t _i = 0; _i < _animationCount; ++_i)
				{
					if (!a_ar.BeginObject(_i)) continue;
					a_ar.Field("ID", a_asset.animationIDs[_i]);
					if (a_isFull)
					{
						Persistence::ArchiveSection _section(a_ar, "Animation");
						a_sub.animations[_i]->Archive(a_ar);
					}
					else
					{
						a_ar.StringField("Name", a_sub.animations[_i]->name);
					}
					a_ar.EndObject();
				}
				a_ar.EndArray();
			}

			// ---- ノード ----
			UINT _nodeCount = static_cast<UINT>(a_asset.originalNodes.size());
			a_ar.Field("NodeCount", _nodeCount);
			if (a_ar.IsLoading()) a_asset.originalNodes.resize(_nodeCount);
			for (UINT _i = 0; _i < _nodeCount; ++_i)
			{
				a_asset.originalNodes[_i].Archive(a_ar, _i);
			}

			a_ar.VectorField("RootNodeIndices", a_asset.rootNodeIndices);
			a_ar.VectorField("BoneNodeIndices", a_asset.boneNodeIndices);
			a_ar.VectorField("MeshNodeIndices", a_asset.meshNodeIndices);
			a_ar.VectorField("CollisionMeshNodeIndices", a_asset.collisionMeshNodeIndices);
			a_ar.VectorField("DrawMeshNodeIndices", a_asset.drawMeshNodeIndices);

			// ---- エディターで足す設定(末尾へ足していく) ----
			ArchiveBoneMasks(a_ar, a_asset.boneMasks);
			ArchiveLodLevels(a_ar, a_asset.lodLevels);
			ArchiveModelOption(a_ar, a_option);
			ArchiveMaterialDefaults(a_ar, a_asset.materialDefaults);

			// ---- 読んだ値の範囲を確かめる(ノードの外を指すものは捨てる) ----
			if (a_ar.IsLoading())
			{
				for (auto& _mask : a_asset.boneMasks)
				{
					std::erase_if(_mask.bones, [&](const BoneWeight& a_bone) { return a_bone.nodeIndex >= _nodeCount; });
				}
				if (a_option)
				{
					std::erase_if(a_option->effectMeshNodeIndices, [&](int a_nodeIdx) { return a_nodeIdx < 0 || a_nodeIdx >= static_cast<int>(_nodeCount); });
				}
			}
			return true;
		}

		/// <summary>
		/// 読み込み・取り込みの最後にやること : ノードの名前のハッシュ、枠のマテリアル、描画コマンド、LOD
		/// </summary>
		/// <param name="a_ctx">ビルドコンテキスト</param>
		/// <param name="a_filePath">モデルのパス(LOD の自分指しの判定に使う)</param>
		/// <param name="a_asset">資産データ</param>
		/// <param name="a_runtime">ランタイムデータ</param>
		void FinishModel(const ResourceBuildContext& a_ctx, const std::string& a_filePath, ModelAssetData& a_asset, ModelRuntimeData& a_runtime);

		/// <summary>
		/// 描画コマンドとモデル全体を囲む球を作る
		/// </summary>
		/// <param name="a_ctx">ビルドコンテキスト</param>
		/// <param name="a_asset">資産データ</param>
		/// <param name="a_runtime">ランタイムデータ</param>
		void CreateDrawCmd(const ResourceBuildContext& a_ctx, const ModelAssetData& a_asset, ModelRuntimeData& a_runtime)
		{
			auto& _resourceManager = *a_ctx.pResourceManager;

			// 描画時用に事前コマンド構築
			for (auto& _meshNodeIdx : a_asset.drawMeshNodeIndices)
			{
				// 描画用ノードからメッシュのインデックスを取得
				for (auto& _meshIdx : a_asset.originalNodes[_meshNodeIdx].meshIndices)
				{
					if (_meshIdx < 0 || static_cast<size_t>(_meshIdx) >= a_runtime.meshes.size()) continue;

					// 描画メッシュハンドルを取得
					const auto& _meshHandle = a_runtime.meshes[_meshIdx];
					auto* _pMesh = _resourceManager.Ref(_meshHandle);
					if (!_pMesh)
					{
						ENGINE_ERRLOG(false, "メッシュが読み込まれていません");
						continue;
					}

					// サブセットごとに描画アイテムを集める
					for (UINT _subIdx = 0; _subIdx < _pMesh->GetMetaData().subsets.size(); ++_subIdx)
					{
						const auto& _subset = _pMesh->GetMetaData().subsets[_subIdx];

						// 面が一枚もなければスキップ
						if (_subset.faceCount == 0) continue;

						// マテリアルの枠が無いサブセットは描けない
						if (_subset.materialNumber >= a_runtime.materials.size())
						{
							ENGINE_ERRLOG(false, "マテリアルの枠がありません : %u", static_cast<UINT>(_subset.materialNumber));
							continue;
						}

						// コマンド作成
						// 実体はリソースマネージャーに置いたままにして、参照先の番号だけを控える
						ModelDrawCommand _cmd = {};
						_cmd.nodeIndex = static_cast<uint16_t>(_meshNodeIdx);
						_cmd.meshHandle = _meshHandle;
						_cmd.materialSlot = static_cast<uint16_t>(_subset.materialNumber);
						_cmd.subIdx = static_cast<uint8_t>(_subIdx);
						a_runtime.drawCommands.push_back(_cmd);
					}
				}
			}

			//--------------------------------------------------------------------------------
			// モデル全体を囲む球 : 描画するメッシュの球を、ノードの変換を掛けてから合わせる。
			// LOD を選ぶときに、画面にどれだけの大きさで映るかを測るのに使う
			//--------------------------------------------------------------------------------
			bool _hasBounds = false;
			for (const auto& _cmd : a_runtime.drawCommands)
			{
				const auto* _pMesh = _resourceManager.Get(_cmd.meshHandle);
				if (!_pMesh) continue;

				const DirectX::XMMATRIX _nodeMat = Math::DX::Load(a_asset.originalNodes[_cmd.nodeIndex].worldTransform);
				DirectX::BoundingSphere _sphere = {};
				_pMesh->GetMetaData().bSphere.Transform(_sphere, _nodeMat);

				if (_hasBounds)
				{
					DirectX::BoundingSphere::CreateMerged(a_runtime.localBounds, a_runtime.localBounds, _sphere);
				}
				else
				{
					a_runtime.localBounds = _sphere;
					_hasBounds = true;
				}
			}
		}

		/// <summary>
		/// LOD モデルを読む(LOD として読まれているモデルは読まない)
		/// </summary>
		/// <param name="a_ctx">ビルドコンテキスト</param>
		/// <param name="a_filePath">モデルのパス</param>
		/// <param name="a_asset">資産データ</param>
		/// <param name="a_runtime">ランタイムデータ</param>
		void LoadLodModels(const ResourceBuildContext& a_ctx, const std::string& a_filePath, const ModelAssetData& a_asset, ModelRuntimeData& a_runtime)
		{
			a_runtime.lodModels.clear();
			if (a_asset.lodLevels.empty()) return;

			// LOD として読まれているモデルは、自分の LOD を読まない
			if (t_lodLoadDepth > 0)
			{
				ENGINE_LOG("LOD モデルが自分の LOD を持っているため無視します(LOD を持てるのは LOD0 だけ) : %s", a_filePath.c_str());
				return;
			}

			auto& _resourceManager = *a_ctx.pResourceManager;
			auto& _assetDB = a_ctx.pAssetDatabase
				? *a_ctx.pAssetDatabase
				: _resourceManager.RefAssetDatabase();

			// 自分自身を LOD に指していたら読まない(読み終わりを自分で待つことになる)
			// ワーカーから読まれるので、値で返す関数だけを使う
			const Core::GUID _selfGUID = _assetDB.GetGUIDFromFilePath(a_filePath);

			++t_lodLoadDepth;
			for (const auto& _level : a_asset.lodLevels)
			{
				Handle<Model> _lodModel = {};

				const bool _isModel = _level.modelGUID.IsValid() && _assetDB.GetTypeFromGUID(_level.modelGUID) == EAssetType::Model;
				if (_isModel && !(_level.modelGUID == _selfGUID))
				{
					_lodModel = _resourceManager.LoadImmediate<Model>(_level.modelGUID, &a_ctx);
				}

				// 読めなかった段も並びを保つために空のまま入れる(描くときに飛ばす)
				a_runtime.lodModels.push_back(std::move(_lodModel));
			}
			--t_lodLoadDepth;
		}

		void FinishModel(const ResourceBuildContext& a_ctx, const std::string& a_filePath, ModelAssetData& a_asset, ModelRuntimeData& a_runtime)
		{
			auto& _resourceManager = *a_ctx.pResourceManager;

			// 各ノードに名前のハッシュ値をつける
			for (auto& _node : a_asset.originalNodes)
			{
				_node.nodeNameHash = Core::String::ToHash(_node.name);
			}

			// 枠のマテリアル : 取り込んだものに、モデルの既定の差し替えを当てる
			a_runtime.slotMaterials = a_runtime.materials;
			for (const ModelMaterialDefault& _default : a_asset.materialDefaults)
			{
				if (!_default.materialGUID.IsValid()) continue;

				for (size_t _i = 0; _i < a_asset.materialIDs.size() && _i < a_runtime.slotMaterials.size(); ++_i)
				{
					if (a_asset.materialIDs[_i] != _default.slotID) continue;

					auto _handle = _resourceManager.LoadImmediate<Material>(_default.materialGUID, &a_ctx);
					if (_handle.IsValid()) a_runtime.slotMaterials[_i] = _handle;
					break;
				}
			}

			// 描画用コマンドの構築
			CreateDrawCmd(a_ctx, a_asset, a_runtime);

			// LOD モデル
			LoadLodModels(a_ctx, a_filePath, a_asset, a_runtime);
		}

		/// <summary>
		/// 名前の並びを作る
		/// </summary>
		/// <typeparam name="T">name を持つ型</typeparam>
		/// <param name="a_items">中身のポインタの並び</param>
		/// <returns>名前の並び</returns>
		template<typename T>
		std::vector<std::string> CollectNames(const std::vector<const T*>& a_items)
		{
			std::vector<std::string> _names = {};
			_names.reserve(a_items.size());
			for (const T* _pItem : a_items) _names.push_back(_pItem ? _pItem->name : std::string());
			return _names;
		}

		/// <summary>
		/// .obmdl を読む
		/// </summary>
		/// <param name="a_ctx">ビルドコンテキスト</param>
		/// <param name="a_filePath">モデルのパス</param>
		/// <returns>読んだモデル</returns>
		Model ReadModelFile(const ResourceBuildContext& a_ctx, const std::string& a_filePath)
		{
			ModelAssetData _asset = {};
			std::optional<ModelOptionData> _option = std::nullopt;
			SubAssets _sub = {};

			bool _isCurrent = false;
			{
				Persistence::Archive _ar(Persistence::Archive::EMode::Load,
					Core::File::GetDirFromPath(a_filePath), Core::File::GetFileNameWithoutExtension(a_filePath), EXTENSION,
					Persistence::Archive::EArchiveFormat::Binary);
				_isCurrent = ArchiveModelFile(_ar, _asset, _option, _sub, true);
			}
			if (!_isCurrent)
			{
				// 2026-11 より前の形(中身を別のファイルに書いていた)。元の .gltf から書き出し直すこと
				ENGINE_WARNING("[Model] 古い形のモデルなので読めません(書き出し直してください) : %s", a_filePath.c_str());
				return Model();
			}

			// ---- 中身を仕上げてリソースマネージャーへ預ける(依存はモデルに記録される) ----
			auto& _resourceManager = *a_ctx.pResourceManager;
			ModelRuntimeData _runtime = {};
			for (auto& _material : _sub.ownedMaterials)
			{
				_material.ResolveReferences(a_ctx);
				_runtime.materials.push_back(_resourceManager.Add(std::move(_material)));
			}
			for (auto& _mesh : _sub.ownedMeshes)
			{
				_mesh.Upload(a_ctx);
				_runtime.meshes.push_back(_resourceManager.Add(std::move(_mesh)));
			}
			for (auto& _animation : _sub.ownedAnimations)
			{
				_runtime.animations.push_back(_resourceManager.Add(std::move(_animation)));
			}

			FinishModel(a_ctx, a_filePath, _asset, _runtime);
			return Model(std::move(_asset), std::move(_runtime), std::move(_option));
		}

		/// <summary>
		/// .gltf を読む(取り込み)
		/// </summary>
		/// <param name="a_ctx">ビルドコンテキスト</param>
		/// <param name="a_filePath">モデルのパス</param>
		/// <returns>読んだモデル</returns>
		Model ReadGLTF(const ResourceBuildContext& a_ctx, const std::string& a_filePath)
		{
			// パース : 読み込んだままの中間素材を得る
			auto _rawModel = GLTF::Load(a_filePath);

			// 加工 : 座標系の変換など、エンジンの仕様へ合わせる
			// TODO: インポート設定はアセットの .meta から読めるようにする
			Processor::ModelImportSettings _importSettings = {};
			Processor::ModelProcessor::Process(_rawModel, _importSettings);

			// コンバート : エンジン形式へ詰め替え、GPU命令をバッチへ積む
			auto _model = Converter::ModelConverter::ConvertModelData(a_ctx, a_filePath, _rawModel);

			ModelAssetData _asset = {};
			_asset.name = Core::File::GetFileName(a_filePath);
			_asset.originalNodes = std::move(_model.originalNodes);
			_asset.rootNodeIndices = _model.rootNodeIndices;
			_asset.boneNodeIndices = _model.boneNodeIndices;
			_asset.meshNodeIndices = _model.meshNodeIndices;
			_asset.collisionMeshNodeIndices = _model.collisionMeshNodeIndices;
			_asset.drawMeshNodeIndices = _model.drawMeshNodeIndices;

			// 番号は名前から作る(書き出したあとも同じ番号になる)
			std::vector<const Material*> _materials = {};
			for (const auto& _material : _model.MaterialVec) _materials.push_back(&_material);
			std::vector<const AnimationData*> _animations = {};
			for (const auto& _animation : _model.AnimationVec) _animations.push_back(&_animation);
			_asset.materialIDs = MakeSubAssetIDs("Material", CollectNames(_materials));
			_asset.animationIDs = MakeSubAssetIDs("Animation", CollectNames(_animations));

			// 登録 : ResourceManagerへ実体を預けてハンドル化する
			auto& _resourceManager = *a_ctx.pResourceManager;
			ModelRuntimeData _runtime = {};
			for (auto& _material : _model.MaterialVec)
			{
				_runtime.materials.push_back(_resourceManager.Add(std::move(_material)));
			}
			for (auto& _mesh : _model.MeshVec)
			{
				_runtime.meshes.push_back(_resourceManager.Add(std::move(_mesh)));
			}
			for (auto& _animation : _model.AnimationVec)
			{
				_runtime.animations.push_back(_resourceManager.Add(std::move(_animation)));
			}

			FinishModel(a_ctx, a_filePath, _asset, _runtime);
			return Model(std::move(_asset), std::move(_runtime));
		}

		/// <summary>
		/// 読む拡張子を選ぶ : .obmdl → .gltf の順(.ojmdl は目録なので読まない)
		/// </summary>
		/// <param name="a_exts">メタに載っている拡張子</param>
		/// <returns>読む拡張子(読めるものが無ければ空)</returns>
		std::string FindReadExtension(const std::vector<std::string>& a_exts)
		{
			if (std::find(a_exts.begin(), a_exts.end(), ".obmdl") != a_exts.end()) return ".obmdl";
			if (std::find(a_exts.begin(), a_exts.end(), ".gltf") != a_exts.end()) return ".gltf";
			return "";
		}
	}

	Model Read(const std::string& a_filePath, const ResourceBuildContext& a_ctx)
	{
		ENGINE_ERRLOG(a_ctx.pResourceManager, "ResourceBuildContext.pResourceManager が空です");
		auto& _assetDB = a_ctx.pAssetDatabase
			? *a_ctx.pAssetDatabase
			: a_ctx.pResourceManager->RefAssetDatabase();

		// ワーカーから読まれるので、データベースの実体ではなく写しを引く
		const auto _assetProp = _assetDB.GetAssetPropertyCopy(a_filePath);
		if (!_assetProp)
		{
			ENGINE_LOG("メタファイルが見つからなかったためモデルの読み込みに失敗 : %s", a_filePath.c_str());
			return Model();
		}

		// 対応していない拡張子はここで弾く : バッチを開く前に判定する
		const std::string _ext = FindReadExtension(_assetProp->extensionsVec);
		if (_ext.empty())
		{
			ENGINE_ERRLOG(false, "読める形のモデルがありません(.obmdl か .gltf が要ります) : %s", a_filePath.c_str());
			return Model();
		}

		// モデル1体分のバッチを開く
		// ここで開いたコマンドリストへ、中身のメッシュ・マテリアル・テクスチャがまとめて積まれる。
		// スコープを抜けるところで1回だけキューへ実行される。
		ResourceBuildScope _scope(&a_ctx);
		const auto& _ctx = _scope.GetContext();

		if (_ext == ".gltf") return ReadGLTF(_ctx, a_filePath);
		return ReadModelFile(_ctx, a_filePath);
	}

	bool Write(const std::string& a_filePath, const Model& a_model, ResourceManager& a_resourceManager)
	{
		// ---- 中身の実体を引く(1つでも無ければ書かない : 欠けたまま書くと中身が消える) ----
		SubAssets _sub = {};
		for (const auto& _handle : a_model.GetMaterialHandles()) _sub.materials.push_back(a_resourceManager.Ref(_handle));
		for (const auto& _handle : a_model.GetMeshHandles()) _sub.meshes.push_back(a_resourceManager.Ref(_handle));
		for (const auto& _handle : a_model.GetAnimationHandles()) _sub.animations.push_back(a_resourceManager.Ref(_handle));

		const auto _hasNull = [](const auto& a_ptrs) { return std::find(a_ptrs.begin(), a_ptrs.end(), nullptr) != a_ptrs.end(); };
		if (_hasNull(_sub.materials) || _hasNull(_sub.meshes) || _hasNull(_sub.animations))
		{
			ENGINE_WARNING("[Model] 中身がそろっていないので書き出しません : %s", a_filePath.c_str());
			return false;
		}

		// 書く値は写しから(Archive は読み書きで同じ関数なので const にできない)
		ModelAssetData _asset = a_model.GetAssestData();
		std::optional<ModelOptionData> _option = a_model.GetOptionData();
		if (_asset.materialIDs.size() != _sub.materials.size() || _asset.animationIDs.size() != _sub.animations.size())
		{
			ENGINE_WARNING("[Model] 番号と中身の数が合わないので書き出しません : %s", a_filePath.c_str());
			return false;
		}

		const std::string _dir = Core::File::GetDirFromPath(a_filePath);
		const std::string _name = Core::File::GetFileNameWithoutExtension(a_filePath);

		// 全部入り(読むのはこちら)
		{
			Persistence::Archive _ar(Persistence::Archive::EMode::Save, _dir, _name, EXTENSION, Persistence::Archive::EArchiveFormat::Binary);
			ArchiveModelFile(_ar, _asset, _option, _sub, true);
		}
		// 目録(メッシュとアニメーションのキーは省く)
		{
			Persistence::Archive _ar(Persistence::Archive::EMode::Save, _dir, _name, EXTENSION, Persistence::Archive::EArchiveFormat::Json);
			ArchiveModelFile(_ar, _asset, _option, _sub, false);
		}
		return true;
	}
}
