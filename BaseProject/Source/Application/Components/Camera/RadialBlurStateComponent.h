#pragma once

namespace App::Component
{
	//==========================================================================================
	// RadialBlurStateComponent
	//
	// ラジアルブラーの実行時の値(保存しない)。RadialBlurComponent と必ず一緒に付く。
	//==========================================================================================
	struct RadialBlurStateComponent
	{
		// 速さから作った今の引きずり量。RadialBlurSpeedSystem が毎フレーム書く
		float currentStrength		= 0.0f;

		// 震え(ボスの咆哮など)で足す引きずり量と、中心のずれ(UV)。
		// RadialBlurShakeSystem が RadialBlurShakeResource から毎フレーム書く
		float shakeStrength			= 0.0f;
		Math::Vector2 shakeCenterOffset = { 0.0f, 0.0f };
		float shakeTime				= 0.0f;	// 揺れの位相を進める時計(秒)

		// 震えているか。震えている間はブラーを切っていても掛ける
		bool IsShaking() const { return shakeStrength > 0.0f; }
	};
}

template<>
struct Engine::ECS::ComponentTraits<App::Component::RadialBlurStateComponent>
{
	static void Edit(CompEditContext& a_context)
	{
		App::Component::RadialBlurStateComponent& _comp = Engine::EditorField::RefValue<App::Component::RadialBlurStateComponent>(a_context.pData);

		// システムが毎フレーム上書きするので表示のみ
		Engine::EditorField::Value("CurrentStrength", "%.3f", _comp.currentStrength);
		Engine::EditorField::Value("ShakeStrength", "%.3f", _comp.shakeStrength);
	}
};
