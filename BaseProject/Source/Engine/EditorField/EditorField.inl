#pragma once

//------------------------------------------------------------------------------------------
// EditorFieldのうち、ResourceManagerを必要とするテンプレート実装。
//
// EditorField.h本体は AnimatorAsset -> StateGraphEditor 経由で
// ResourceManagerより先に読まれるため、ResourceManagerを持ち込めない。
// そのため「ロードまで行うアセット欄」だけをこちらに分けている。
// AssetField<TResource> を使う側はこのファイルをインクルードする。
//------------------------------------------------------------------------------------------
#include "EditorField.h"
#include "Engine/Resource/Manager/ResourceManager/ResourceManager.h"

namespace Engine::EditorField
{
	template<typename TResource, typename THandle>
	bool AssetField(
		const Engine::EngineServices& a_services,
		const char* a_label,
		Core::GUID& a_inoutGUID,
		THandle& a_inoutHandle
	)
	{
		GUID _selectedGUID = {};
		// 種別は型から引く : 型と違う種別の一覧を出すことが無い
		if (!AssetPicker(a_services, a_label, Resource::AssetTraits<TResource>::TYPE, a_inoutGUID, _selectedGUID))
		{
			return false;
		}

		if (!a_services.pResourceManager) return false;

		// ハンドルとGUIDを更新
		a_inoutHandle = a_services.pResourceManager->LoadImmediate<TResource>(_selectedGUID);
		a_inoutGUID = _selectedGUID;
		return true;
	}
}
