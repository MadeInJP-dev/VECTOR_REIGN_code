#pragma once

#include "Engine/EditorField/EditorField.h"

namespace App::Component
{
	//==========================================================================================
	// BodyRecoilComponent
	//
	// 武器を撃ったときに、持っている機体の腕・肩をどれだけ揺らすか。
	//
	// ・撃ったら WeaponBodyRecoilSystem が、取り付け口(手・肩の左右)に合った反動のレイヤーを
	//   機体のアニメーターで頭から再生させる(トリガー Recoil<口>、強さは Recoil<口>Weight)。
	//   揺れ方はアニメーター(PlayerBase の反動のレイヤー)のクリップが決める。ここは強さだけ。
	// ・撃ち方のコンポーネントと肩の武器(MissileFireComponent)の必須コンポーネントなので、
	//   プレハブに書かなくても既定値で付く。アニメーターに反動のレイヤーが無い機体では何もしない。
	//==========================================================================================
	struct BodyRecoilComponent
	{
		float strength = 1.0f;		// 反動のレイヤーの効き(0 で揺らさない。1 でクリップどおり)

		// 実行中(保存しない) : 肩の武器が撃った数(増えたぶんだけ揺らす)
		int lastMissileFireCount = 0;
	};
}

template<>
struct Engine::ECS::ComponentTraits<App::Component::BodyRecoilComponent>
{
	static void Archive(Engine::Persistence::Archive& a_ar, void* a_pData)
	{
		App::Component::BodyRecoilComponent& _comp = Engine::EditorField::RefValue<App::Component::BodyRecoilComponent>(a_pData);
		a_ar.Field("strength", _comp.strength);
	}

	static void Edit(CompEditContext& a_context)
	{
		App::Component::BodyRecoilComponent& _comp = Engine::EditorField::RefValue<App::Component::BodyRecoilComponent>(a_context.pData);

		Engine::EditorField::Field("Strength", _comp.strength, 0.01f, 0.0f, 2.0f);
		Engine::EditorField::Tooltip("撃ったときに機体の腕・肩を揺らす強さ(反動のレイヤーの効き)。0 で揺らさない");
	}
};
