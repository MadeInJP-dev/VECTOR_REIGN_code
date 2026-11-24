#pragma once

namespace Engine::ECS { class World; }

namespace App::System
{
	/// <summary>読み込んだ AnimatorComponent の GUID から、アニメーターの設計図(.ojanim)のハンドルを引く</summary>
	class AnimatorFixupSystem
	{
	public:

		/// <summary>タスクを登録する</summary>
		/// <param name="a_world">ワールド</param>
		static void Init(Engine::ECS::World& a_world);
	};
}
