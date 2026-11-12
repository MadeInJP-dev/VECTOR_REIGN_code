#pragma once

#include "Engine/ECS/World/World.h"
#include "Engine/EditorField/EditorField.inl"
#include "Engine/Graphics/Animation/Animator/PoseModifier/AnimatorInput.h"

namespace App::Component
{
	//==========================================================================================
	// AnimatorInputComponent
	//
	// アニメーターのポーズ処理(加算・腰のひねり・構え)へ渡す入力。保存しない。
	// AnimatorInputSystem が毎フレーム機体の状態から書き、アニメーターが読む。
	// AnimatorComponent の必須コンポーネントなので、プレハブに書かなくても付く。
	//==========================================================================================
	struct AnimatorInputComponent
	{
		Engine::Graphics::Animation::AnimatorInput input = {};
	};
}

template<>
struct Engine::ECS::ComponentTraits<App::Component::AnimatorInputComponent>
{
	static void Edit(CompEditContext& a_context)
	{
		const App::Component::AnimatorInputComponent& _comp = Engine::EditorField::RefValue<App::Component::AnimatorInputComponent>(a_context.pData);
		const auto& _input = _comp.input;

		Engine::EditorField::Value("Look", "yaw %.1f / pitch %.1f", _input.lookYawDeg, _input.lookPitchDeg);
		Engine::EditorField::Value("Locked", "%s", _input.isLocked ? "yes" : "no");
		Engine::EditorField::Value("Ground", "%s", _input.hasGroundState ? (_input.isGround ? "ground" : "air") : "(none)");
		Engine::EditorField::Value("Dash / Boost", "%s / %s", _input.isChargeDashing ? "yes" : "no", _input.isBoost ? "yes" : "no");
	}
};
