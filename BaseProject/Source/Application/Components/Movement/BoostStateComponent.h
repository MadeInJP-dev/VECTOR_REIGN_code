#pragma once

namespace App::Component
{
	/// <summary>
	/// ブーストの実行中の状態(ブースト中か・燃料・踏み込みの残り)。
	///
	/// ・書くのは RobotBoostSystem と ChargeDashSystem(ダッシュの燃料)。順序は明示で決めてある。
	///   読むのは見た目・音・UI(Thruster / BoosterEffect / BoostSound / UIGauge)。
	/// ・BoostParamsComponent の必須コンポーネントなので、プレハブに書かなくても付く。保存しない。
	/// </summary>
	struct BoostStateComponent
	{
		bool isBoosting = false;		// 実際に現在ブースト中か(燃料切れなどで押してても飛べない場合があるため)。上昇も含む

		// --- ブーストボタンでの推力(上昇は含まない) ---
		// 上昇中は isBoosting がすでに立っているので、その立ち上がりだけでは
		// 「上昇中にブーストを吹かし始めた」瞬間が分からない。踏み込みの演出と始動音はこちらを見る
		bool isThrusting = false;		// ブーストボタンで推力が出ているか
		bool isThrustStart = false;		// ブーストボタンで推力が出始めたフレームか(RobotBoostSystem が書き、次のフレームに読まれる)

		float currentFuel = 100.0f;		// 現在の燃料/エネルギー

		// --- 初動の状態 ---
		float tapBoostTimer = 0.0f;							// 初動が残っている秒数
		Math::Vector3 tapBoostDir = { 0.0f, 0.0f, 0.0f };	// 蹴り出した向き(水平)
	};
}

template<>
struct Engine::ECS::ComponentTraits<App::Component::BoostStateComponent>
{
	static void Edit(CompEditContext& a_context)
	{
		App::Component::BoostStateComponent& _comp = Engine::EditorField::RefValue<App::Component::BoostStateComponent>(a_context.pData);
		Engine::EditorField::Field("Is Boosting (Active)", _comp.isBoosting);
		Engine::EditorField::Value("Thrusting", "%s", _comp.isThrusting ? "true" : "false");
		Engine::EditorField::Value("Fuel", "%.1f", _comp.currentFuel);
		Engine::EditorField::Value("TapBoostTimer", "%.2f", _comp.tapBoostTimer);
	}
};
