#include "AttachmentItemBase.h"

#include "Engine/ECS/Schedule/SystemContext.h"	// ObjectContext が運ぶサービス群
#include "Engine/ECS/World/World.h"
#include "Engine/Resource/Manager/ResourceManager/ResourceManager.h"
#include "Engine/Resource/Data/Prefab/Prefab.h"
#include "Engine/EditorField/EditorField.h"

namespace App::Object::Garage
{
	//======================================================================================
	// 読み込み : プレハブを読み、種類が合っていれば性能を引く
	//======================================================================================
	void AttachmentItemBase::Load(Engine::GameObject::ObjectContext& a_context)
	{
		m_stats = {};
		m_prefabHandle = {};
		if (!m_entry.prefabGUID.IsValid()) return;
		if (!a_context.pWorld || !a_context.pServices || !a_context.pServices->pResourceManager) return;

		auto& _rm = *a_context.pServices->pResourceManager;
		m_prefabHandle = _rm.LoadImmediate<Engine::Resource::Prefab>(m_entry.prefabGUID);

		const auto* _pPrefab = _rm.Get(m_prefabHandle);
		if (!_pPrefab)
		{
			ENGINE_WARNING("[Garage] アタッチメントのプレハブを読めません : %s", m_entry.name.c_str());
			return;
		}
		if (!IsMatchPrefab(*a_context.pWorld, *_pPrefab))
		{
			ENGINE_WARNING("[Garage] %s に付けられない武器が一覧にあります : %s", GetKindName(), m_entry.name.c_str());
			return;
		}

		m_stats = BuildStats(a_context, *_pPrefab);
	}

	//======================================================================================
	// シリアライズ
	//======================================================================================
	void AttachmentItemBase::Archive(Engine::Persistence::Archive& a_ar)
	{
		a_ar.GUIDField("PrefabGUID", m_entry.prefabGUID);
		a_ar.StringField("Name", m_entry.name);
		a_ar.GUIDField("IconGUID", m_entry.iconGUID);
		a_ar.StringField("Description", m_entry.description);
	}

	//======================================================================================
	// インスペクター
	//======================================================================================
	bool AttachmentItemBase::DrawInspector(Engine::GameObject::ObjectContext& a_context)
	{
		if (!a_context.pServices) return false;

		bool _isChanged = false;
		_isChanged |= Engine::EditorField::Field("Name", m_entry.name);
		_isChanged |= Engine::EditorField::AssetField(*a_context.pServices, "Prefab", Engine::Resource::EAssetType::Prefab, m_entry.prefabGUID);
		_isChanged |= Engine::EditorField::AssetField(*a_context.pServices, "Icon", Engine::Resource::EAssetType::Texture, m_entry.iconGUID);
		_isChanged |= Engine::EditorField::MultilineField("Description", m_entry.description);
		if (!m_stats.isValid) Engine::EditorField::WarningText("性能を引けていない(%s の武器のプレハブか確かめる)", GetKindName());
		return _isChanged;
	}
}
