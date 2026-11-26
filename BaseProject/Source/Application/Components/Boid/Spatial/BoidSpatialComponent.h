#pragma once

namespace App::Component
{
	/// <summary>
	/// ボイドを空間分割用クラスに登録した際の情報
	/// </summary>
	struct BoidSpatialComponent 
	{
		Math::Vector3 gridPos = {};
	};
}
