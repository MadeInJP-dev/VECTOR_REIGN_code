#pragma once

namespace Engine::ECS { class World; }

namespace App::System
{
	//==========================================================================================
	// AnimatorInputSystem
	//
	// 機体の状態(向き・視点・ロック相手・速度・接地・チャージダッシュ・ブースト)を
	// AnimatorInputComponent へ写す。持っていないものは既定値(地上・止まっている・ロックしていない)。
	// 旧 AdditivePoseSystem / LowerBodyTurnSystem が直接読んでいた値を、そのままの意味で写す。
	//==========================================================================================
	class AnimatorInputSystem
	{
	public:

		/// <summary>システムを登録する</summary>
		/// <param name="a_world">登録先のワールド</param>
		static void Init(Engine::ECS::World& a_world);
	};
}
