#include "Model.h"

#include "../../Manager/ResourceManager/ResourceManager.h"
#include "../../Manager/AssetDatabase/AssetDatabase.h"

#include "Core/BinaryHelper/BinaryHelper.h"

namespace Engine::Resource
{
	void Model::Release()
	{
		
	}
	uint32_t Model::GetAnimationIDFromHandle(const Handle<AnimationData>& a_handle) const
	{
		for (size_t _i = 0; _i < m_runtimeData.animations.size() && _i < m_AssetData.animationIDs.size(); ++_i)
		{
			if (m_runtimeData.animations[_i] == a_handle) return m_AssetData.animationIDs[_i];
		}
		return 0;
	}
	Handle<AnimationData> Model::GetAnimationHandleFromID(uint32_t a_id) const
	{
		if (a_id == 0) return {};
		for (size_t _i = 0; _i < m_AssetData.animationIDs.size() && _i < m_runtimeData.animations.size(); ++_i)
		{
			if (m_AssetData.animationIDs[_i] == a_id) return m_runtimeData.animations[_i];
		}
		return {};
	}
	Handle<Material> Model::ResolveMaterial(uint16_t a_slot, std::span<const MaterialSlotOverride> a_overrides) const
	{
		if (a_slot >= m_runtimeData.slotMaterials.size()) return {};

		// エンティティの差し替え : 枠の番号で突き合わせる(並びが変わっても同じ枠を指す)
		if (!a_overrides.empty() && a_slot < m_AssetData.materialIDs.size())
		{
			const uint32_t _slotID = m_AssetData.materialIDs[a_slot];
			for (const MaterialSlotOverride& _override : a_overrides)
			{
				if (_override.slotID == _slotID && _override.handle.IsValid()) return _override.handle;
			}
		}

		// モデルの既定を当てたもの(当てていなければ取り込んだもの)
		return m_runtimeData.slotMaterials[a_slot];
	}
	int Model::FindMaterialSlot(uint32_t a_slotID) const
	{
		for (size_t _i = 0; _i < m_AssetData.materialIDs.size(); ++_i)
		{
			if (m_AssetData.materialIDs[_i] == a_slotID) return static_cast<int>(_i);
		}
		return -1;
	}
	void Model::SetSlotMaterial(uint16_t a_slot, const Handle<Material>& a_handle)
	{
		if (a_slot >= m_runtimeData.slotMaterials.size() || a_slot >= m_runtimeData.materials.size()) return;
		m_runtimeData.slotMaterials[a_slot] = a_handle.IsValid() ? a_handle : m_runtimeData.materials[a_slot];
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

	void ArchiveMaterialDefaults(Persistence::Archive& a_ar, std::vector<ModelMaterialDefault>& a_defaults)
	{
		size_t _count = a_ar.IsLoading() ? 0 : a_defaults.size();
		if (!a_ar.BeginArray("MaterialDefaults", _count)) return;

		a_defaults.resize(_count);
		for (size_t _i = 0; _i < _count; ++_i)
		{
			if (!a_ar.BeginObject(_i)) continue;
			a_ar.Field("SlotID", a_defaults[_i].slotID);
			a_ar.Field("MaterialGUID", a_defaults[_i].materialGUID);
			a_ar.EndObject();
		}
		a_ar.EndArray();
	}
}
