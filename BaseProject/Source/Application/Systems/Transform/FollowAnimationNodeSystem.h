#pragma once
namespace Engine::ECS { class World; }

namespace App::System
{
	/// <summary>
	///  HierarchyComponent で紐づいた親モデルの、指定アニメーションノードの
	///  ワールド行列に自分のLocalTransformを追従させるシステム。
	/// </summary>
	class FollowAnimationNodeSystem
	{
	public:

		static void Init(Engine::ECS::World& a_world);
	};
}
