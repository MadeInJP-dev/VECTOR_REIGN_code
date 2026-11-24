#pragma once

namespace Engine::ECS { class World; }

namespace App::System
{
	/// <summary>
	/// AudioListenerComponent を持つエンティティ(プレイヤー)の位置・向きを
	/// 毎フレーム AudioManager へ送るシステム。
	/// </summary>
	class AudioListenerSystem
	{
	public:

		static void Init(Engine::ECS::World& a_world);
	};
}
