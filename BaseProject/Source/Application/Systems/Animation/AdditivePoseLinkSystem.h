#pragma once

#include "Engine/ECS/System/ISystem.h"

namespace App::System
{
	// AnimatorAsset が持つ加算ポーズのボーン定義を、
	// モデルのノードインデックスへ解決してプールへ展開する。
	class AdditivePoseLinkSystem : public Engine::ECS::ISystem
	{
	public:


		void Init(Engine::ECS::World& a_world) override;
	};
}
