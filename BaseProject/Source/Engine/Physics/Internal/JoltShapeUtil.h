#pragma once

#include <Jolt/Jolt.h>
#include <Jolt/Physics/Collision/Shape/ScaledShape.h>

//==========================================================================================
// Jolt の形状を見る小さな関数(PhysicsWorld の .cpp どうしで使う)
//==========================================================================================
namespace Engine::Physics::Internal
{
	/// <summary>
	/// 形状が判定メッシュか(拡大率を被せたものは中身を見る)。
	/// 地形を置き換えた高さ場も、判定メッシュとして作ったものなので同じ扱いにする
	/// </summary>
	inline bool IsMeshShape(const JPH::Shape* a_pShape)
	{
		if (!a_pShape) return false;
		if (a_pShape->GetSubType() == JPH::EShapeSubType::Scaled)
		{
			a_pShape = static_cast<const JPH::ScaledShape*>(a_pShape)->GetInnerShape();
		}
		return a_pShape->GetSubType() == JPH::EShapeSubType::Mesh
			|| a_pShape->GetSubType() == JPH::EShapeSubType::HeightField;
	}
}
