#pragma once

#include "Engine/ECS/System/ISystem.h"

namespace App::System
{
	/// <summary>
	/// エフェクト(EffectRuntimeComponent)が借りているサウンドインスタンスを AudioManager へ返却するシステム
	/// AudioManager のプールはアプリ寿命なので、返さないとエンティティを消しても
	/// インスタンスが残り続ける(シーンを跨ぐたびに増えていく)
	/// </summary>
	class SoundFreeSystem : public Engine::ECS::ISystem
	{
	public:


		void Init(Engine::ECS::World& a_world) override;
	};
}
