#pragma once

namespace Engine::ECS { class World; }

namespace App::System
{
	// 加算ポーズ用に確保したボーン配列を返却する。
	// AnimationMatrixFreeSystem に相乗りさせると、加算ポーズを持たないエンティティが
	// クエリから漏れてノードポーズが解放されなくなるため、独立したシステムにしている。
	class AdditivePoseFreeSystem
	{
	public:


		static void Init(Engine::ECS::World& a_world);
	};
}
