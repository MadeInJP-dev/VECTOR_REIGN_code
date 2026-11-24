#include "ObjectMetaRegistry.h"

namespace Engine::GameObject
{
	std::unique_ptr<BaseObject> ObjectMetaRegistry::CreateFromSaved(uint32_t a_savedValue) const
	{
		return Create(ResolveTypeID(a_savedValue));
	}

	ObjectTypeID ObjectMetaRegistry::GetTypeID(const std::string& a_name) const
	{
		auto _it = m_nameMap.find(a_name);
		if (_it != m_nameMap.end())
		{
			return _it->second;
		}
		return INVALID_OBJECT_TYPE_ID;
	}

	ObjectTypeID ObjectMetaRegistry::GetTypeID(TypeInfo::TypeKey a_key) const
	{
		auto _it = m_typeKeyMap.find(a_key);
		if (_it != m_typeKeyMap.end())
		{
			return _it->second;
		}
		return INVALID_OBJECT_TYPE_ID;
	}

	ObjectTypeID ObjectMetaRegistry::ResolveTypeID(uint32_t a_savedValue) const
	{
		// 保存されている値がそのままタイプID
		return IsValid(a_savedValue) ? static_cast<ObjectTypeID>(a_savedValue) : INVALID_OBJECT_TYPE_ID;
	}

	const ObjectMeta& ObjectMetaRegistry::GetMeta(ObjectTypeID a_id) const
	{
		auto _it = m_metaMap.find(a_id);
		if (_it != m_metaMap.end())
		{
			return _it->second;
		}

		// 未登録時は空メタを返す(静的なので寿命は安全)
		static const ObjectMeta EMPTY = {};
		return EMPTY;
	}

	std::unique_ptr<BaseObject> ObjectMetaRegistry::Create(ObjectTypeID a_id) const
	{
		auto _it = m_funcMap.find(a_id);
		if (_it != m_funcMap.end() && _it->second.create)
		{
			return _it->second.create();
		}
		return nullptr;
	}
}
