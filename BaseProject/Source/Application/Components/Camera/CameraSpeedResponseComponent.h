#pragma once

namespace App::Component
{
	//==========================================================================================
	// CameraSpeedResponseComponent
	//
	// 「今どれくらい速いか」を 0..1 に正規化し、なます設定。カメラ本体に付ける。
	// 結果(TPSCameraStateComponent::currentSpeed01)を引き・画角・ブラーが使う。
	//
	//     speed   = |水平速度| + |上下速度| × verticalSpeedWeight を合成した速さ
	//     speed01 = clamp(speed / speedReference, 0, 1)
	//
	// 空中戦では上下の速さも臨場感に効くので混ぜるが、ただ落ちているだけで
	// カメラが暴れないように重みで加減する(0 にすれば水平のみ)。
	//==========================================================================================
	struct CameraSpeedResponseComponent
	{
		float speedReference		= 30.0f;	// 全開とみなす速度(m/s)。ブースト速度あたりが目安
		float verticalSpeedWeight	= 0.6f;		// 速度へ上下成分を混ぜる割合(0=水平のみ)

		// speed01 自体の追従レート。
		// 上下の速度は加減速を通さず目標速度がそのまま出るので、上下ブーストの瞬間は速さが
		// 1フレームで跳ねる。それを直接効かせるとカメラが一気に動くため、なましてから配る。
		// 大きくするほど跳ねがそのまま出る。0 以下にすると速度レスポンスが止まる
		float speedResponseRate		= 6.0f;
	};
}

template<>
struct Engine::ECS::ComponentTraits<App::Component::CameraSpeedResponseComponent>
{
	static void Archive(Engine::Persistence::Archive& a_ar, void* a_pData)
	{
		App::Component::CameraSpeedResponseComponent& _comp = Engine::EditorField::RefValue<App::Component::CameraSpeedResponseComponent>(a_pData);
		a_ar.Field("speedReference", _comp.speedReference);
		a_ar.Field("verticalSpeedWeight", _comp.verticalSpeedWeight);
		a_ar.Field("speedResponseRate", _comp.speedResponseRate);
	}

	static void Edit(CompEditContext& a_context)
	{
		App::Component::CameraSpeedResponseComponent& _comp = Engine::EditorField::RefValue<App::Component::CameraSpeedResponseComponent>(a_context.pData);

		Engine::EditorField::Field("SpeedReference", _comp.speedReference, 0.5f, 0.1f, 500.0f);
		Engine::EditorField::Field("VerticalSpeedWeight", _comp.verticalSpeedWeight, 0.01f, 0.0f, 1.0f);
		Engine::EditorField::Field("SpeedResponseRate", _comp.speedResponseRate, 0.1f, 0.0f, 60.0f);
		Engine::EditorField::Tooltip("小さいほど速度変化の効きがゆっくり立ち上がる");
	}
};
