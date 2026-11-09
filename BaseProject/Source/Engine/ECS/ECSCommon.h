#pragma once

namespace Engine::ECS
{
	// エンティティの情報
	using Generation = uint32_t;
	using EntityIndex = uint32_t;

	using Entity = uint64_t;

	// 型情報をビット変換
	using ComponentTypeID = uint32_t;

	// 上限・エラー数値
	namespace Limits
	{
		constexpr uint32_t MAX_ENTITIES = 100000;
		constexpr uint32_t MAX_COMPONENT_TYPES = 200;

		// システムの依存に数えられるリソースの型の上限(ResourceTypeID がこれ未満であること)
		constexpr uint32_t MAX_RESOURCE_TYPES = 128;

		constexpr Entity INVALID_ENTITY = UINT64_MAX;

		constexpr ComponentTypeID INVALID_COMPONENTTYPEID = UINT8_MAX;
	}

	constexpr uint32_t ENTITY_INDEX_BITS = 32;
	constexpr uint32_t GENERATION_BITS = 32;

	// コンポーネントタイプのビットセット
	using Signature = std::bitset<ECS::Limits::MAX_COMPONENT_TYPES>;

	// リソースの型のビットセット(システムの依存の宣言に使う。添え字は ResourceTypeID)
	using ResourceSignature = std::bitset<ECS::Limits::MAX_RESOURCE_TYPES>;

	//--------------------------------------------------------------------------------------
	// シグネチャの添え字として使えるタイプIDか
	//
	// 未登録の型は INVALID_COMPONENTTYPEID(=255)で返ってくるが、シグネチャは
	// MAX_COMPONENT_TYPES(=200)ビットしかないので、そのまま test / set に渡すと
	// std::out_of_range で落ちる。ビットを触る前に必ずこれを通すこと
	//--------------------------------------------------------------------------------------
	constexpr bool IsValidTypeID(ComponentTypeID a_typeID)
	{
		return a_typeID < ECS::Limits::MAX_COMPONENT_TYPES;
	}

	// 型名(ログ用)は Core::TypeInfo::GetTypeName<T>() を使う。
	// 未登録の型はレジストリに名前が無いので、警告やエラーで型を示すときに使う

	using Flg = uint8_t;
};

