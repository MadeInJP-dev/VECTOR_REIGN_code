#include "LegacyAnimatorCache.h"

#include "AnimatorLegacyConvert.h"
#include "../Animator.h"
#include "Engine/Resource/Data/AnimatorAsset/AnimatorAsset.h"
#include "Engine/Resource/Data/Model/Model.h"
#include "Engine/Resource/Manager/ResourceManager/ResourceManager.h"
#include "Engine/Resource/Manager/AssetDatabase/AssetDatabase.h"

namespace Engine::Graphics::Animation
{
	// Animator の完全型が要るので .cpp に置く
	LegacyAnimatorCache::LegacyAnimatorCache() = default;
	LegacyAnimatorCache::~LegacyAnimatorCache() = default;

	const Animator* LegacyAnimatorCache::Request(
		Resource::ResourceManager& a_rResourceManager,
		const Core::GUID& a_baseGUID,
		const Core::GUID& a_upperGUID,
		UINT a_upperBoneMaskHash,
		float a_upperWeight)
	{
		if (!a_baseGUID.IsValid()) return nullptr;

		const bool _hasUpper = a_upperGUID.IsValid();
		Key _key;
		_key.baseGUID = a_baseGUID;
		_key.upperGUID = a_upperGUID;
		_key.upperBoneMaskHash = _hasUpper ? a_upperBoneMaskHash : 0;
		_key.upperWeight = _hasUpper ? a_upperWeight : 0.0f;

		auto _it = m_animators.find(_key);
		if (_it != m_animators.end()) return _it->second.pAnimator;

		// 旧ファイルの隣に新しい形式があれば、アセットとして読んで使う
		const std::string _legacyPath = a_rResourceManager.RefAssetDatabase().GetFilePathFromGUID(a_baseGUID);
		if (!_legacyPath.empty())
		{
			const std::string _layeredPath = Core::File::GetDirFromPath(_legacyPath) + Core::File::GetFileNameWithoutExtension(_legacyPath) + ".ojanim";
			const Core::GUID _layeredGUID = a_rResourceManager.RefAssetDatabase().GetGUIDFromFilePath(_layeredPath);
			if (_layeredGUID.IsValid())
			{
				Entry _entry;
				_entry.assetHandle = a_rResourceManager.LoadImmediate<Animator>(_layeredGUID);
				_entry.pAnimator = a_rResourceManager.Get(_entry.assetHandle);
				if (_entry.pAnimator)
				{
					const Animator* _pAnimator = _entry.pAnimator;
					m_animators.emplace(_key, std::move(_entry));
					return _pAnimator;
				}
			}
		}

		// 旧アセットとモデルを読む
		const auto _baseHandle = a_rResourceManager.LoadImmediate<Resource::AnimatorAsset>(a_baseGUID);
		const Resource::AnimatorAsset* _pBase = a_rResourceManager.Get(_baseHandle);
		if (!_pBase) return nullptr;

		const Resource::AnimatorAsset* _pUpper = nullptr;
		if (_hasUpper)
		{
			const auto _upperHandle = a_rResourceManager.LoadImmediate<Resource::AnimatorAsset>(a_upperGUID);
			_pUpper = a_rResourceManager.Get(_upperHandle);
		}

		const auto _modelHandle = a_rResourceManager.LoadImmediate<Resource::Model>(_pBase->GetModelGUID());
		const Resource::Model* _pModel = a_rResourceManager.Get(_modelHandle);

		// 変換して参照を解決する
		AnimatorLegacyConvert::LegacyUpperLayer _upper;
		_upper.pAsset = _pUpper;
		_upper.boneMaskHash = a_upperBoneMaskHash;
		_upper.weight = a_upperWeight;

		auto _upAnimator = std::make_unique<Animator>();
		if (!AnimatorLegacyConvert::Convert(*_pBase, _pUpper ? &_upper : nullptr, _pModel, *_upAnimator))
		{
			ENGINE_WARNING("[LegacyAnimatorCache] %s の変換で写せなかったものがあります(ログを参照)", _pBase->GetName().c_str());
		}
		_upAnimator->ResolveReferences(a_rResourceManager);

		Entry _entry;
		_entry.pAnimator = _upAnimator.get();
		_entry.upConverted = std::move(_upAnimator);

		const Animator* _pAnimator = _entry.pAnimator;
		m_animators.emplace(_key, std::move(_entry));
		return _pAnimator;
	}
}
