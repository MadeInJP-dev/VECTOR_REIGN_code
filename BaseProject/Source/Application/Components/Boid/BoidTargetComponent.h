#pragma once

namespace App::Component
{
	//==========================================================================================
	// BoidTargetComponent
	//
	// ボイドが向かう目標地点。書くのは FollowLeaderSystem(追従先の位置)、
	// 読むのは BoidSteeringSystem(Seek)。
	//
	// ・毎フレーム書かれる値なので、読むだけの操舵の設定(BoidSteeringParamsComponent)とは分ける。
	//   同じ型だと、読むだけの側まで書き手とぶつかる。
	// ・BoidSteeringParamsComponent の必須コンポーネントなので、プレハブに書かなくても付く。
	//   毎フレーム書き直すので保存しない。
	//==========================================================================================
	struct BoidTargetComponent
	{
		Math::Vector3 targetPos = { 0.0f, 0.0f, 0.0f };	// 目標地点(ワールド)
	};
}

template<>
struct Engine::ECS::ComponentTraits<App::Component::BoidTargetComponent>
{
	static void Edit(CompEditContext& a_context)
	{
		App::Component::BoidTargetComponent& _comp = Engine::EditorField::RefValue<App::Component::BoidTargetComponent>(a_context.pData);

		// 毎フレーム書き直される値なので表示のみ
		Engine::EditorField::Value("TargetPos", "%.2f, %.2f, %.2f", _comp.targetPos.x, _comp.targetPos.y, _comp.targetPos.z);
	}
};
