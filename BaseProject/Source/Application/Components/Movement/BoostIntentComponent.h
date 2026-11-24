#pragma once

namespace App::Component
{
	//==========================================================================================
	// BoostIntentComponent
	//
	// ブーストの入力(押した瞬間・押しているか)と、上昇の入力。
	//
	// ・書くのは入力を作る側 : InputMoveSystem(プレイヤー)、HumanoidBossController(人型ボス)、
	//   DeathBoostGateSystem(死亡中は消す)。
	//   読むのは RobotBoostSystem。見た目・音は RobotBoostSystem が決めた BoostStateComponent を見る。
	// ・上昇(isAscendIntent)はブーストのボタンとは別。押している間、燃料を使って真上へ上がる。
	//   人型ボスは上下を移動入力(MoveIntent.y)で決めるので書かない。
	// ・BoostParamsComponent の必須コンポーネントなので、プレハブに書かなくても付く。保存しない。
	//==========================================================================================
	struct BoostIntentComponent
	{
		bool isBoostTriger = false;		// ブーストボタンが押された瞬間
		bool isBoostIntent = false;		// ブーストボタンが押されているか
		bool isAscendIntent = false;	// 上昇ボタンが押されているか
	};
}

template<>
struct Engine::ECS::ComponentTraits<App::Component::BoostIntentComponent>
{
	static void Edit(CompEditContext& a_context)
	{
		App::Component::BoostIntentComponent& _comp = Engine::EditorField::RefValue<App::Component::BoostIntentComponent>(a_context.pData);
		Engine::EditorField::Field("Boost Triger (Input)", _comp.isBoostTriger);
		Engine::EditorField::Field("Boost Intent (Input)", _comp.isBoostIntent);
		Engine::EditorField::Field("Ascend Intent (Input)", _comp.isAscendIntent);
	}
};
