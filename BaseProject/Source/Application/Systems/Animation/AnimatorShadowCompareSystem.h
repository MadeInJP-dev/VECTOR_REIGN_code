#pragma once

namespace Engine::ECS { class World; }

namespace App::System
{
	//==========================================================================================
	// AnimatorShadowCompareSystem(移行の間だけ。計画の Step 9 で消す)
	//
	// アニメーターのポーズ処理(PoseModifier)が、旧システム(加算・腰のひねり・構え)と同じ結果になるかを影で比べる。
	//   1. AnimatorSystem の後で、レイヤーまで合成したローカルのポーズを写す
	//   2. 旧コンポーネントの値から同じ設定のポーズ処理を作り、写しに掛ける
	//   3. 旧システムが掛け終わったポーズ(CalcNode の前)と比べ、違ったノードをログへ出す
	// Debug ビルドでは常に、Release では環境変数 VR_ANIMATOR_SHADOW があるときだけ動く。
	// dt が 0 のフレームは旧の加算が丸ごと抜けて意図した差になるので比べない
	//==========================================================================================
	class AnimatorShadowCompareSystem
	{
	public:

		/// <summary>システムを登録する</summary>
		/// <param name="a_world">登録先のワールド</param>
		static void Init(Engine::ECS::World& a_world);
	};
}
