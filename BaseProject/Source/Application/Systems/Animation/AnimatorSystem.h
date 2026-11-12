#pragma once

namespace Engine::ECS { class World; }

namespace App::System
{
	//==========================================================================================
	// AnimatorSystem
	//
	// アニメーターのインスタンスを1フレーム進める(ステート遷移・クリップ・レイヤーの合成)。
	// 処理はインスタンスにあり、ここはチャンクを回して呼ぶだけ。
	//
	// ・移行の間は local までを作る。加算・腰のひねり・構え・CalcNode・Skinning は旧システムが後ろで掛ける
	// ・1体のインスタンスに触るのはそのチャンクを回すワーカーだけなので、ロックはしない
	//==========================================================================================
	class AnimatorSystem
	{
	public:

		/// <summary>システムを登録する</summary>
		/// <param name="a_world">登録先のワールド</param>
		static void Init(Engine::ECS::World& a_world);
	};
}
