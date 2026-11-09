#pragma once

namespace Engine::ECS { class World; }

namespace App::System
{
	// AnimatorAsset が持つ加算ポーズのボーン定義を、
	// モデルのノードインデックスへ解決してプールへ展開する。
	class AdditivePoseLinkSystem
	{
	public:


		static void Init(Engine::ECS::World& a_world);
	};
}
