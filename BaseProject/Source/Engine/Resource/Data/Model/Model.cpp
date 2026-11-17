#include "Model.h"

#include "Engine/Resource/Manager/ResourceManager/ResourceManager.h"
#include "Engine/Resource/Manager/AssetDatabase/AssetDatabase.h"

#include "Core/BinaryHelper/BinaryHelper.h"

namespace Engine::Resource
{
	namespace
	{
		/// <summary>
		/// 番号で配列を引く(無効・範囲外なら nullptr)
		/// </summary>
		template<typename T, typename Index>
		T* FindByIndex(std::vector<T>& a_vec, Index a_index)
		{
			if (!a_index.IsValid() || a_index.value >= a_vec.size()) return nullptr;
			return &a_vec[a_index.value];
		}
		template<typename T, typename Index>
		const T* FindByIndex(const std::vector<T>& a_vec, Index a_index)
		{
			if (!a_index.IsValid() || a_index.value >= a_vec.size()) return nullptr;
			return &a_vec[a_index.value];
		}
	}

	void Model::Release()
	{
		// メッシュは GPU の領域を持っている(返すのは GPU が使い終わってから : Mesh::Release が預ける)
		for (auto& _mesh : m_runtimeData.meshes) _mesh.Release();
		for (auto& _material : m_runtimeData.materials) _material.Release();
		for (auto& _animation : m_runtimeData.animations) _animation.Release();

		m_runtimeData.meshes.clear();
		m_runtimeData.materials.clear();
		m_runtimeData.animations.clear();
		m_runtimeData.drawCommands.clear();
		m_materialRenderCache = {};
		m_drawCommandCache = {};
		++m_revision;
	}

	const Mesh* Model::GetMesh(MeshIndex a_index) const
	{
		return FindByIndex(m_runtimeData.meshes, a_index);
	}

	const Material* Model::GetMaterial(MaterialIndex a_index) const
	{
		return FindByIndex(m_runtimeData.materials, a_index);
	}

	Material* Model::RefMaterial(MaterialIndex a_index)
	{
		return FindByIndex(m_runtimeData.materials, a_index);
	}

	Mesh* Model::RefMesh(MeshIndex a_index)
	{
		return FindByIndex(m_runtimeData.meshes, a_index);
	}

	AnimationData* Model::RefAnimation(AnimationIndex a_index)
	{
		return FindByIndex(m_runtimeData.animations, a_index);
	}

	const AnimationData* Model::GetAnimation(AnimationIndex a_index) const
	{
		return FindByIndex(m_runtimeData.animations, a_index);
	}

	AnimationIndex Model::FindAnimation(uint32_t a_id) const
	{
		if (a_id == 0) return {};
		for (size_t _i = 0; _i < m_AssetData.animationIDs.size() && _i < m_runtimeData.animations.size(); ++_i)
		{
			if (m_AssetData.animationIDs[_i] == a_id) return AnimationIndex(static_cast<uint16_t>(_i));
		}
		return {};
	}

	uint32_t Model::GetAnimationID(AnimationIndex a_index) const
	{
		if (!a_index.IsValid() || a_index.value >= m_AssetData.animationIDs.size()) return 0;
		return m_AssetData.animationIDs[a_index.value];
	}

	uint32_t Model::AddAnimation(AnimationData&& a_animation, const std::string& a_name)
	{
		const uint32_t _id = MakeSubAssetIDs("Animation", { a_name }).front();
		if (FindAnimation(_id).IsValid())
		{
			ENGINE_WARNING("[Model] %s にはアニメーション %s がすでにあります", m_AssetData.name.c_str(), a_name.c_str());
			return 0;
		}

		a_animation.name = a_name;
		m_AssetData.animationIDs.push_back(_id);
		m_runtimeData.animations.push_back(std::move(a_animation));
		++m_revision;
		return _id;
	}
	const BoneMask* Model::FindBoneMask(UINT a_nameHash) const
	{
		for (const auto& _mask : m_AssetData.boneMasks)
		{
			if (_mask.nameHash == a_nameHash) return &_mask;
		}
		return nullptr;
	}

	void ArchiveBoneMasks(Persistence::Archive& a_ar, std::vector<BoneMask>& a_masks)
	{
		// 追加前に書き出された .mdl は末尾にこのデータが無い。
		// そのときは要素数が読めず 0 のままなので、レイヤー無しとして読まれる
		size_t _maskCount = a_ar.IsLoading() ? 0 : a_masks.size();
		if (!a_ar.BeginArray("BoneMasks", _maskCount)) return;

		a_masks.resize(_maskCount);
		for (size_t _i = 0; _i < _maskCount; ++_i)
		{
			if (!a_ar.BeginObject(_i)) continue;

			auto& _mask = a_masks[_i];
			a_ar.StringField("Name", _mask.name);

			size_t _boneCount = a_ar.IsLoading() ? 0 : _mask.bones.size();
			if (a_ar.BeginArray("Bones", _boneCount))
			{
				_mask.bones.resize(_boneCount);
				for (size_t _j = 0; _j < _boneCount; ++_j)
				{
					if (!a_ar.BeginObject(_j)) continue;
					a_ar.Field("NodeIndex", _mask.bones[_j].nodeIndex);
					a_ar.Field("Weight", _mask.bones[_j].weight);
					a_ar.EndObject();
				}
				a_ar.EndArray();
			}

			if (a_ar.IsLoading())
			{
				_mask.nameHash = Core::String::ToHash(_mask.name);
			}
			a_ar.EndObject();
		}
		a_ar.EndArray();
	}

	void ArchiveModelOption(Persistence::Archive& a_ar, std::optional<ModelOptionData>& a_option)
	{
		// 追加前に書き出された .mdl は末尾にこのデータが無い。
		// そのときは要素数が読めず 0 のままなので、設定無しとして読まれる
		ModelOptionData _data = (a_ar.IsSaving() && a_option) ? *a_option : ModelOptionData{};
		a_ar.VectorField("EffectMeshNodeIndices", _data.effectMeshNodeIndices);

		if (a_ar.IsLoading() && !_data.effectMeshNodeIndices.empty())
		{
			a_option = std::move(_data);
		}
	}

	void ArchiveLodLevels(Persistence::Archive& a_ar, std::vector<ModelLodLevel>& a_levels)
	{
		// 追加前に書き出された .mdl は末尾にこのデータが無い。
		// そのときは要素数が読めず 0 のままなので、LOD 無しとして読まれる
		size_t _levelCount = a_ar.IsLoading() ? 0 : a_levels.size();
		if (!a_ar.BeginArray("LodLevels", _levelCount)) return;

		// 壊れたデータで要素数が膨らんでいても、上限までしか持たない
		const size_t _keepCount = (std::min)(_levelCount, MAX_MODEL_LOD_LEVELS);
		if (a_ar.IsLoading()) a_levels.resize(_keepCount);

		for (size_t _i = 0; _i < _levelCount; ++_i)
		{
			if (!a_ar.BeginObject(_i)) continue;

			ModelLodLevel _dummy = {};
			auto& _level = (_i < a_levels.size()) ? a_levels[_i] : _dummy;
			a_ar.GUIDField("ModelGUID", _level.modelGUID);
			a_ar.Field("ScreenSize", _level.screenSize);

			a_ar.EndObject();
		}
		a_ar.EndArray();
	}
	std::vector<uint32_t> MakeSubAssetIDs(std::string_view a_kind, const std::vector<std::string>& a_names)
	{
		std::vector<uint32_t> _ids = {};
		_ids.reserve(a_names.size());

		std::unordered_map<std::string, int> _seenCount = {};
		for (size_t _i = 0; _i < a_names.size(); ++_i)
		{
			// 空の名前は添え字で区別する(GLTF のマテリアルは名前が無いことがある)
			std::string _name = a_names[_i].empty() ? ("#" + std::to_string(_i)) : a_names[_i];

			// 同じ名前が2つ目以降なら数を足す : 並びが同じなら毎回同じ番号になる
			const int _count = ++_seenCount[_name];
			if (_count > 1) _name += "#" + std::to_string(_count);

			uint32_t _id = static_cast<uint32_t>(Core::String::ToHash(std::string(a_kind) + ":" + _name));
			if (_id == 0) _id = 1;		// 0 は「無し」
			_ids.push_back(_id);
		}
		return _ids;
	}

}
