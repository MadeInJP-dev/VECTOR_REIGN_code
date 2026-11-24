#pragma once

namespace App::Component
{
	//==========================================================================================
	// GroundStateComponent
	//
	// 足元の接地判定の結果。書くのは RayCollisionSystem(Physics 帯)だけ。
	//
	// ・物理の結果なので、アニメーションの状態とは別の型にしてある。
	//   同居させると「状態を読みたいだけ」の側まで接地判定の書き手とぶつかり、
	//   読みを宣言すると依存が循環する(人型ボスの行動決定のシステムなど)。
	// ・付けるのは RayCollisionSystem の Start タスク(RayColliderComponent を持つものへ自動で足す)。
	//   プレハブに入れなくてよい。
	// ・読むのは PlayerIntentSystem(アニメーターの IsGround)と HumanoidBossController(降下の抑制)。
	// ・実行中の値だけなので保存しない。
	//==========================================================================================
	struct GroundStateComponent
	{
		bool isGround = false;		// 足元の範囲内に地面があるか(ジャンプ上昇中は false)
	};
}

template<>
struct Engine::ECS::ComponentTraits<App::Component::GroundStateComponent>
{
	static void Edit(CompEditContext& a_context)
	{
		App::Component::GroundStateComponent& _comp = Engine::EditorField::RefValue<App::Component::GroundStateComponent>(a_context.pData);

		// 毎フレーム計算される値なので表示のみ
		Engine::EditorField::Value("IsGround", "%s", _comp.isGround ? "true" : "false");
	}
};
