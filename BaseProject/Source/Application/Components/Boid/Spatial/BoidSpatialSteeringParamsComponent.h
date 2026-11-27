#pragma once

#include "BoidSpatialComponent.h"

namespace App::Component
{
	/// <summary>
	/// 群れの操舵(分離・整列・結合・目標への追従)と向きの設定。保存される。
	/// システムは読むだけ(BoidSteeringSystem / SwarmLookSystem)。
	///
	/// ・所属(BoidMembershipComponent)と目標地点(BoidTargetComponent)は別の型にしてあり、
	///   どちらも必須コンポーネントとして自動で付く。
	/// ・maxSpeed / maxSteeringForce は SwarmBossController が生成時にリーダーの速さから上書きする。
	/// </summary>
	struct BoidSpatialSteeringParamsComponent
	{
		UINT gridRadius = 0;					// 自身がいるグリッドを中心として周囲何個分のグリッドを調べるか

		float separationDistance = 0.0f;		// 反発力を受けなくなる境界
		float separationWeight = 1.0f;			// 反発力の重さ

		float neighborDistance = 0.0f;			// 軍隊行動する範囲
		float alignmentWeight = 1.0f;			// 周囲の進行速度の重さ
		float cohesionWeight = 1.0f;			// 周囲の平均位置へ向かう重さ

		float maxSteeringForce = 1.0f;			// 力の最大値

		// 移動スピード
		float minSpeed = 0.0f;					// 最低限維持するスピード
		float maxSpeed = 0.0f;					// 最大スピード

		// 境界線
		float margin = 0.0f;
		float boundaryWeight = 1.0f;
	};
}

template<>
struct Engine::ECS::ComponentTraits<App::Component::BoidSpatialSteeringParamsComponent>
{
	// 所属と目標地点は実行中の値なので、プレハブに書かずに自動で付ける
	using Requires = Engine::ECS::RequireComponents<App::Component::BoidSpatialComponent>;

	static void Archive(Engine::Persistence::Archive& a_ar, void* a_pData)
	{
		App::Component::BoidSpatialSteeringParamsComponent& _comp = Engine::EditorField::RefValue<App::Component::BoidSpatialSteeringParamsComponent>(a_pData);
		a_ar.Field("gridRadius", _comp.gridRadius);
		a_ar.Field("separationDistance", _comp.separationDistance);
		a_ar.Field("separationWeight", _comp.separationWeight);

		a_ar.Field("alignmentWeight", _comp.alignmentWeight);
		a_ar.Field("cohesionWeight", _comp.cohesionWeight);

		a_ar.Field("maxSteeringForce", _comp.maxSteeringForce);

		a_ar.Field("minSpeed", _comp.minSpeed);
		a_ar.Field("maxSpeed", _comp.maxSpeed);

		// 後から足した値は末尾へ(バイナリの並びを崩さないため)
		a_ar.Field("neighborDistance", _comp.neighborDistance);
		a_ar.Field("margin", _comp.margin);
		a_ar.Field("boundaryWeight", _comp.boundaryWeight);
	}

	static void Edit(CompEditContext& a_context)
	{
		App::Component::BoidSpatialSteeringParamsComponent& _comp = Engine::EditorField::RefValue<App::Component::BoidSpatialSteeringParamsComponent>(a_context.pData);
		Engine::EditorField::Field("gridRadius", _comp.gridRadius);
		Engine::EditorField::Field("separationDistance", _comp.separationDistance);
		Engine::EditorField::Field("separationWeight", _comp.separationWeight);
		Engine::EditorField::Line();
		Engine::EditorField::Field("neighborDistance", _comp.neighborDistance);
		Engine::EditorField::Field("alignmentWeight", _comp.alignmentWeight);
		Engine::EditorField::Field("cohesionWeight", _comp.cohesionWeight);
		Engine::EditorField::Line();
		Engine::EditorField::Field("maxSteeringForce", _comp.maxSteeringForce);

		Engine::EditorField::Field("minSpeed", _comp.minSpeed);
		Engine::EditorField::Field("maxSpeed", _comp.maxSpeed);
		Engine::EditorField::Line();
		Engine::EditorField::Field("margin", _comp.margin);
		Engine::EditorField::Field("boundaryWeight", _comp.boundaryWeight);
	}
};
