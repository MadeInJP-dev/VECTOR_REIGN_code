#pragma once

#include "ResourceTypeID.h"
#include "ResourceWrapper.h"
#include "Core/Debug/DebugLog.h"

namespace Engine::ECS
{
	//==========================================================================================
	// ワールド寿命のリソース置き場
	//
	// 型ごとに1つだけ持つ(シングルトンリソース)。登録は初期化時のみで、
	// 実行中は引くだけ。アプリ寿命のものは EngineServices に置くこと。
	//==========================================================================================
	class ResourceStore
	{
	public:

		// リソースの登録 : すでにあれば何もしない
		template<typename ResourceType, typename... Args>
		void Add(Args&&... a_args);

		// リソースの参照(書き換え可) : 無ければ止める
		template<typename ResourceType>
		ResourceType& Ref();

		// リソースの参照(読み取り専用) : 無ければ止める
		template<typename ResourceType>
		const ResourceType& Get() const;

		// リソース生存チェック
		template<typename ResourceType>
		bool Has() const;

		// 番号からの参照(型を知らない保存・編集の処理用) : 無ければ nullptr
		void* NRef(ResourceTypeID a_id)
		{
			return (a_id < m_resourceArray.size() && m_resourceArray[a_id]) ? m_resourceArray[a_id]->RefData() : nullptr;
		}

		// 登録されている全リソース : 添え字が ResourceTypeID、未登録は nullptr。参照のみ(プロファイラ用)
		const auto& GetResourceArray() const { return m_resourceArray; }

	private:

		// 型に対応するリソースを探す : 無ければ止める
		template<typename ResourceType>
		ResourceType& FindData() const;

	private:

		// インターフェースポインタでリソースを保存する。
		// ID は 0 から詰めて振られるので、システムが毎回引いても配列の添え字1回で届く
		std::array<std::unique_ptr<IResourceWrapper>, Limits::MAX_RESOURCE_TYPES> m_resourceArray = {};
	};

	template<typename ResourceType, typename ...Args>
	inline void ResourceStore::Add(Args && ...a_args)
	{
		// ID取得
		ResourceTypeID _id = GetResourceTypeID<ResourceType>();

		// 上限を超えたら置き場所が無い(型が増えたら Limits::MAX_RESOURCE_TYPES を増やす)
		if (_id >= m_resourceArray.size())
		{
			ENGINE_ERROR("ECS::World : Too many resource types (%s)", std::string(TypeInfo::GetTypeName<ResourceType>()).c_str());
			ENGINE_ERRLOG(false, "ECS::World : リソースの型が上限を超えました");
			std::abort();
		}

		if (!m_resourceArray[_id])
		{
			// unique_ptrを使って安全にアップキャストして保持
			// ランタイム中では行わずに初期登録時のみ走る
			m_resourceArray[_id] = std::make_unique<ResourceWrapper<ResourceType>>(std::forward<Args>(a_args)...);
		}
	}

	template<typename ResourceType>
	inline ResourceType& ResourceStore::Ref()
	{
		return FindData<ResourceType>();
	}

	template<typename ResourceType>
	inline const ResourceType& ResourceStore::Get() const
	{
		return FindData<ResourceType>();
	}

	template<typename ResourceType>
	inline ResourceType& ResourceStore::FindData() const
	{
		// IDを検索
		ResourceTypeID _id = GetResourceTypeID<ResourceType>();

		// 見つからなければ止める。
		// 参照で返すので返せるものが無く、ログだけ出して進むと nullptr を参照外しする
		if (_id >= m_resourceArray.size() || !m_resourceArray[_id])
		{
			ENGINE_ERROR("ECS::World : Resource not found (%s)", std::string(TypeInfo::GetTypeName<ResourceType>()).c_str());
			ENGINE_ERRLOG(false, "ECS::World : 登録されていないリソースです");
			std::abort();
		}

		// RTTIによる型チェックを行わずに型が一致している前提でキャスト
		auto* _wrapper = static_cast<ResourceWrapper<ResourceType>*>(m_resourceArray[_id].get());
		return _wrapper->data;
	}

	template<typename ResourceType>
	inline bool ResourceStore::Has() const
	{
		// 置き場所に実体があるかどうかを返す
		ResourceTypeID _id = GetResourceTypeID<ResourceType>();
		return _id < m_resourceArray.size() && m_resourceArray[_id];
	}
}
