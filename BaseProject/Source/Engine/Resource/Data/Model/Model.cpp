#include "Model.h"

#include "../../Manager/ResourceManager/ResourceManager.h"
#include "../../Manager/AssetDatabase/AssetDatabase.h"

#include "Core/BinaryHelper/BinaryHelper.h"

namespace Engine::Resource
{
	void Model::Release()
	{
		
	}
	Core::GUID Model::GetAnimationGUIDFromHandle(const Handle<AnimationData>& a_handle) const
	{
		// セーブ時の1回だけ線形探索
		for (size_t _i = 0; _i < m_runtimeData.animations.size(); ++_i)
		{
			if (m_runtimeData.animations[_i] == a_handle)
			{
				// 同じインデックスのGUIDを返す
				return m_AssetData.animationGUIDs[_i];
			}
		}

		// 見つからなかった場合
		return Core::GUID();
	}
	Handle<AnimationData> Model::GetAnimationHandleFromGUID(const Core::GUID& a_guid) const
	{
		// セーブ時の1回だけ線形探索
		for (size_t _i = 0; _i < m_AssetData.animationGUIDs.size(); ++_i)
		{
			if (m_AssetData.animationGUIDs[_i] == a_guid)
			{
				// 同じインデックスのGUIDを返す
				return m_runtimeData.animations[_i];
			}
		}

		// 見つからなかった場合
		return Handle<AnimationData>();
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
}
