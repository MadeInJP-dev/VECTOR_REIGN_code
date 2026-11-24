#pragma once

namespace Engine::ECS { class World; }

namespace App::System
{
	/// <summary>体力が減ったモデルを一瞬白く光らせる(HitFlashComponent → ModelComponent::flashEmissive)システム</summary>
	class HitFlashSystem
	{
	public:

		static void Init(Engine::ECS::World& a_world);
	};
}
