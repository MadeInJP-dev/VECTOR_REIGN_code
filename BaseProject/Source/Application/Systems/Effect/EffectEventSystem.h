#pragma once

namespace Engine::ECS { class World; }

namespace App::System
{
	/// <summary>
	/// EffectEventsComponent の対応表を見て、出来事(生まれた・死んだ・攻撃を受けた)が起きたら
	/// 登録されている EffectAsset をその場に出すシステム。
	/// 対応表のハンドルの解決と先読み(Fixup)もここで受け持つ。
	/// </summary>
	class EffectEventSystem
	{
	public:

		static void Init(Engine::ECS::World& a_world);
	};
}
