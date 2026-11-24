#pragma once

namespace Engine::ECS { class World; }

namespace App::System
{
	/// <summary>
	/// ブースターの噴射エフェクトの置き方と、吹かした瞬間の膨らみを
	/// EffectAssetComponent へ書き込むシステム。
	/// </summary>
	class BoosterEffectSystem
	{
	public:

		static void Init(Engine::ECS::World& a_world);
	};
}
