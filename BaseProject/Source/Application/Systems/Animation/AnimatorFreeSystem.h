#pragma once

namespace Engine::ECS { class World; }

namespace App::System
{
	//==========================================================================================
	// AnimatorFreeSystem
	//
	// アニメーターの遷移パラメータの実体(ItemPool<StateMachineInstance>)をプールへ返す。
	// 実体はワールドのリソースにあり、コンポーネントの解放フック(エンジンのサービスしか受け取らない)
	// からは触れないので、Release フェーズのシステムで返す。
	// 以前はどこからも返しておらず、エンティティを消すたびにプールへ残っていた。
	//==========================================================================================
	class AnimatorFreeSystem
	{
	public:
		static void Init(Engine::ECS::World& a_world);
	};
}
