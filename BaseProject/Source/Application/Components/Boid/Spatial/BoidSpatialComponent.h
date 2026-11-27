#pragma once

namespace App::Component
{
	/// <summary>
	/// ボイドを空間分割用クラスに登録した際の情報
	/// </summary>
	struct BoidSpatialComponent 
	{
		uint32_t gridIndex = -1;
		uint32_t maxEntryCount = 100;		// 一つの周囲のセルにエンティティが集まりすぎたとき用の対策
	};
}
