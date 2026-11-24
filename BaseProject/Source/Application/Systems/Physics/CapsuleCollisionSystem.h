#pragma once

namespace Engine::ECS { class World; }

namespace App::System
{
	/// <summary>
	/// カプセルコライダーのテスト用システム
	/// カプセルをコリジョンワールドに問い合わせ、結果をデバッグワイヤーで表示する
	/// </summary>
	class CapsuleCollisionSystem
	{
	public:

		static void Init(Engine::ECS::World& a_world);
	};
}
