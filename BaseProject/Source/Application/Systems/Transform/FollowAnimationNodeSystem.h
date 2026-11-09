#pragma once
#include "Engine/ECS/System/ISystem.h"

namespace App::System
{
	//==============================================================================
	// FollowAnimationNodeSystem
	//  HierarchyComponent で紐づいた親モデルの、指定アニメーションノードの
	//  ワールド行列に自分のLocalTransformを追従させるシステム。
	//==============================================================================
	class FollowAnimationNodeSystem : public Engine::ECS::ISystem
	{
	public:

		void Init(Engine::ECS::World& a_world) override;
	};
}
