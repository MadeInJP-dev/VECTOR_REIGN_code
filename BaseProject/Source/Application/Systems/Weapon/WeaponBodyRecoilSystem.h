#pragma once

namespace Engine::ECS { class World; }

namespace App::System
{
	/// <summary>武器を撃ったとき、持っている機体のアニメーターの反動のレイヤー(手・肩の左右)を頭から再生させるシステム</summary>
	class WeaponBodyRecoilSystem
	{
	public:

		/// <summary>タスクを登録する</summary>
		/// <param name="a_world">ワールド</param>
		static void Init(Engine::ECS::World& a_world);
	};
}
