#pragma once

namespace App::Component
{
	//==========================================================================================
	// TPSFollowComponent
	//
	// TPSカメラの基本の追従(オフセット・追従速度・速さに応じた引き)の設定。カメラ本体に付ける。
	//
	// 追従はフレームレート非依存の指数減衰で行う:
	//     t = 1 - exp(-rate * dt)
	// rate が大きいほど速く追いつき、0 にすると追従しない(置いていかれる)。
	//==========================================================================================
	struct TPSFollowComponent
	{
		// y はピボットの高さ、z は引きの距離(負で後ろ)
		Math::Vector3 offset = { 0.0f, 0.0f, 0.0f };

		// 追従速度(1秒あたりの減衰レート)
		// ※ posRate* が効くのは CameraFramingComponent を持たないカメラだけ。
		//    持つカメラは「枠から出たぶんだけ寄せる」方式になる。
		float posRateHorizontal	= 9.0f;		// ピボットの水平追従。小さいほど機体が先行して見える
		float posRateVertical	= 4.0f;		// ピボットの垂直追従。水平より遅くすると上昇/落下が柔らかくなる
		float orbitRate			= 10.0f;	// オービット回転(視点の向き)の追従

		// 速度に応じた引き
		float speedPullBack		= 0.15f;	// 速度1あたり何m後ろへ引くか
		float maxPullBack		= 5.0f;		// 引きの上限(m)
		float pullBackRate		= 3.0f;		// 引き量そのものの追従速度(伸び/戻りの滑らかさ)
	};
}

template<>
struct Engine::ECS::ComponentTraits<App::Component::TPSFollowComponent>
{
	static void Archive(Engine::Persistence::Archive& a_ar, void* a_pData)
	{
		App::Component::TPSFollowComponent& _comp = Engine::EditorField::RefValue<App::Component::TPSFollowComponent>(a_pData);
		a_ar.Field("posRateHorizontal", _comp.posRateHorizontal);
		a_ar.Field("posRateVertical", _comp.posRateVertical);
		a_ar.Field("orbitRate", _comp.orbitRate);
		a_ar.Field("speedPullBack", _comp.speedPullBack);
		a_ar.Field("maxPullBack", _comp.maxPullBack);
		a_ar.Field("pullBackRate", _comp.pullBackRate);
		a_ar.Field("offset", _comp.offset);
	}

	static void Edit(CompEditContext& a_context)
	{
		App::Component::TPSFollowComponent& _comp = Engine::EditorField::RefValue<App::Component::TPSFollowComponent>(a_context.pData);

		Engine::EditorField::HelpText("Offset");
		Engine::EditorField::Field("Offset", _comp.offset);
		Engine::EditorField::Tooltip("y : ピボットの高さ / z : 引きの距離(負で後ろ)");

		Engine::EditorField::Line();
		Engine::EditorField::HelpText("追従レート");
		Engine::EditorField::Field("高さ方向の追従レート", _comp.posRateHorizontal, 0.1f, 0.0f, 60.0f);
		Engine::EditorField::Field("横方向の追従レート", _comp.posRateVertical, 0.1f, 0.0f, 60.0f);
		Engine::EditorField::Field("追従対象が回転した際の追従レート", _comp.orbitRate, 0.1f, 0.0f, 60.0f);

		Engine::EditorField::Line();
		Engine::EditorField::HelpText("Speed Pull Back");
		Engine::EditorField::Field("SpeedPullBack", _comp.speedPullBack, 0.01f, 0.0f, 5.0f);
		Engine::EditorField::Field("MaxPullBack", _comp.maxPullBack, 0.1f, 0.0f, 50.0f);
		Engine::EditorField::Field("PullBackRate", _comp.pullBackRate, 0.1f, 0.0f, 60.0f);
	}
};
