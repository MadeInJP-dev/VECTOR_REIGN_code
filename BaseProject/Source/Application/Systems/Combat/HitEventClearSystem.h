#pragma once

namespace Engine::ECS { class World; }

namespace App::System
{
	/// <summary>
	/// 毎フレーム先頭で HitEventResource の配列をクリアするシステム。
	/// 「産む前に前フレーム分を消す」ため PreUpdate に置く。
	/// CollisionEventClearSystem と役割は同じだが、
	/// こちらはコンポーネントではなくワールドリソースを触るのでカスタムタスクで登録する。
	/// </summary>
	class HitEventClearSystem
	{
	public:

		static void Init(Engine::ECS::World& a_world);
	};
}
