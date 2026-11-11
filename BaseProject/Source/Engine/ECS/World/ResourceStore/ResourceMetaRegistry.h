#pragma once

#include "ResourceTypeID.h"
#include "Core/Debug/DebugLog.h"

namespace Engine::ECS
{
	// リソースに付随する処理。空なら nullptr
	struct ResourceFunc
	{
		void(*archive)(Persistence::Archive&, void*) = nullptr;		// シーンと一緒に保存する処理
		void(*edit)(ResourceEditContext&) = nullptr;				// エディター上から操作する処理
	};

	// リソースの名前と処理
	struct ResourceMeta
	{
		std::string		name = "none";							// 保存データのキー
		ResourceTypeID	typeID = 0;
		ResourceFunc	func = {};
	};

	//==========================================================================================
	// 保存と編集の対象にするリソースの一覧
	//
	// プロセスに1つだけ置く(持ち主は ECSEngine)。ここへ登録したものだけが
	// シーンと一緒に保存され、エディターに出る。毎フレーム書き換わるだけのリソースは登録しない。
	//
	// シーンを保存する Engine 側が、ゲーム側のリソースの型を知らずに済むようにするためのもの。
	// ファイルには名前で書くので、登録の順番を変えても保存データは壊れない
	//==========================================================================================
	class ResourceMetaRegistry
	{
	public:

		ResourceMetaRegistry() = default;
		~ResourceMetaRegistry() = default;

		ResourceMetaRegistry(const ResourceMetaRegistry&) = delete;
		ResourceMetaRegistry& operator=(const ResourceMetaRegistry&) = delete;

		/// <summary>
		/// リソースを登録する
		/// </summary>
		/// <typeparam name="Resource">ResourceTraits を書いたリソースの型</typeparam>
		/// <param name="a_name">保存データのキー。別の型と被らないこと</param>
		template<typename Resource>
		void RegisterType(const std::string& a_name);

		/// <summary>
		/// 名前から引く
		/// </summary>
		/// <param name="a_name">保存データのキー</param>
		/// <returns>未登録なら nullptr</returns>
		const ResourceMeta* Find(const std::string& a_name) const
		{
			const auto _it = m_nameIndexMap.find(a_name);
			return (_it != m_nameIndexMap.end()) ? &m_metaVec[_it->second] : nullptr;
		}

		// 登録されている全リソース(登録順)
		const std::vector<ResourceMeta>& GetAll() const { return m_metaVec; }

	private:

		std::unordered_map<std::string, size_t>	m_nameIndexMap;	// 名前から m_metaVec の添え字へ
		std::vector<ResourceMeta>				m_metaVec;
	};

	template<typename Resource>
	inline void ResourceMetaRegistry::RegisterType(const std::string& a_name)
	{
		if (m_nameIndexMap.contains(a_name))
		{
			ENGINE_ERRLOG(false, "同じ名前のリソースが既に登録されています(名前は保存データのキー)");
			return;
		}

		ResourceMeta _meta = {};
		_meta.name = a_name;
		_meta.typeID = GetResourceTypeID<Resource>();

		if constexpr (requires (Persistence::Archive& a_ar, void* a_pData) { ResourceTraits<Resource>::Archive(a_ar, a_pData); })
		{
			_meta.func.archive = ResourceTraits<Resource>::Archive;
		}
		else if constexpr (requires { &ResourceTraits<Resource>::Archive; })
		{
			// 名前はあるのに引数が合わない = 黙って保存されなくなる。気付けるように止める
			static_assert(sizeof(Resource) == 0, "ResourceTraits<T>::Archive は (Persistence::Archive&, void*) で書くこと");
		}

		if constexpr (requires (ResourceEditContext& a_context) { ResourceTraits<Resource>::Edit(a_context); })
		{
			_meta.func.edit = ResourceTraits<Resource>::Edit;
		}
		else if constexpr (requires { &ResourceTraits<Resource>::Edit; })
		{
			static_assert(sizeof(Resource) == 0, "ResourceTraits<T>::Edit は (ResourceEditContext&) で書くこと");
		}

		m_nameIndexMap.emplace(a_name, m_metaVec.size());
		m_metaVec.push_back(std::move(_meta));
	}
}
