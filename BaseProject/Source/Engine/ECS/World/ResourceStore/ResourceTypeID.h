#pragma once

namespace Engine::ECS
{
	// リソースに割り振るID
	using ResourceTypeID = uint32_t;

	// 次に振るID(GetResourceTypeID だけが進める)
	inline ResourceTypeID s_nextResourceTypeID = 0;

	/// <summary>
	/// 型ごとの番号を返す。RTTI に依存しない
	/// </summary>
	template<typename T>
	ResourceTypeID GetResourceTypeID()
	{
		static ResourceTypeID _id = s_nextResourceTypeID++;
		return _id;
	}
}
