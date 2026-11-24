#pragma once

namespace Engine::ECS { class World; }

namespace App::System
{
	/// <summary>
	/// アニメーターのインスタンス(ワールドの ItemPool&lt;AnimatorInstance&gt;)と、
	/// インスタンスが持つポーズの範囲(ノードポーズ・ボーン行列)を返す。
	/// 実体はワールドのリソースにあり、コンポーネントの解放フック(エンジンのサービスしか受け取らない)
	/// からは触れないので、Release フェーズのシステムで返す。
	/// </summary>
	class AnimatorFreeSystem
	{
	public:

		/// <summary>システムを登録する</summary>
		/// <param name="a_world">登録先のワールド</param>
		static void Init(Engine::ECS::World& a_world);
	};
}
