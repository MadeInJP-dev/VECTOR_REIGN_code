#pragma once

namespace Engine::ECS { class World; }

namespace App::System
{
	// クリップ適用後・ワールド行列計算前に、ノードのローカル行列へ加算回転を合成する。
	//
	// 実行順が重要:
	//   AnimationSystem(バインドポーズリセット + クリップ適用)
	//     ↓
	//   AdditivePoseSystem   ← ここ
	//     ↓
	//   CalcNodeSystem(local → world)
	//
	// AnimationSystem より前で書き込むとバインドポーズリセットで消える。
	class AdditivePoseSystem
	{
	public:


		static void Init(Engine::ECS::World& a_world);
	};
}
