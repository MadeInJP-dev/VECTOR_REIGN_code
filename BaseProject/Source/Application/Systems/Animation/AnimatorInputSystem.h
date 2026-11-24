#pragma once

namespace Engine::ECS { class World; }

namespace App::System
{
	//==========================================================================================
	// AnimatorInputSystem
	//
	// 機体の状態(向き・視点・ロック相手・速度・接地・チャージダッシュ・ブースト)を
	// AnimatorInputComponent へ写す。持っていないものは既定値(地上・止まっている・ロックしていない)。
	// ポーズ処理(加算・腰のひねり)はこの値だけを読み、機体のコンポーネントを直接読まない。
	//==========================================================================================
	class AnimatorInputSystem
	{
	public:

		/// <summary>システムを登録する</summary>
		/// <param name="a_world">登録先のワールド</param>
		static void Init(Engine::ECS::World& a_world);
	};
}
