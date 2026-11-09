#pragma once

namespace Engine::ECS { class World; }

namespace App::System
{
	//==========================================================================================
	// 物理空間(Jolt)のボディを消す(Release)
	//
	// エンティティが消えるとき(シーンの終了・作り直しを含む)は必ずこのフェーズを通る。
	// 解放フック(ComponentTraits::Release)はワールドを受け取れないので、
	// シーンごとの PhysicsWorld へ返すのはこちらで行う
	//==========================================================================================
	class PhysicsBodyFreeSystem
	{
	public:

		static void Init(Engine::ECS::World& a_world);
	};
}
