#pragma once

namespace Engine::ECS { class World; }

namespace App::System
{
	/// <summary>
	/// エフェクト(EffectRuntimeComponent)が借りているサウンドインスタンスを AudioManager へ返却するシステム
	/// AudioManager のプールはアプリ寿命なので、返さないとエンティティを消しても
	/// インスタンスが残り続ける(シーンを跨ぐたびに増えていく)
	/// </summary>
	class SoundFreeSystem
	{
	public:


		static void Init(Engine::ECS::World& a_world);
	};
}
