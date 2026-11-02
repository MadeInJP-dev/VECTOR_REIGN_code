#pragma once

#include "Engine/EditorField/EditorField.h"

namespace App::Component
{
	//==========================================================================================
	// WeaponRecoilComponent
	//
	// 手持ちの武器を1発撃ったときの、カメラへの反動。
	//
	// ・プレイヤーの武器が撃ったときだけ効く(敵の武器に付いていても何もしない)。
	//   撃ったかどうかは WeaponFireComponent::isFired、揺らすのは CameraShakeResource 経由。
	//   書くのは WeaponRecoilSystem、カメラを揺らすのは CameraShakeSystem。
	// ・撃ち方のコンポーネントの必須コンポーネントなので、プレハブに書かなくても既定値で付く。
	//   連射の速い武器は1発あたりを小さくすること(揺れは撃つたびに足される)。
	//==========================================================================================
	struct WeaponRecoilComponent
	{
		float shake = 0.1f;		// 揺れの元(trauma)へ足す量(0〜1)。合計は CameraShakeResource::maxTrauma で頭打ち
		float kick = 0.15f;		// 視点の跳ね上げ(度)。合計は CameraShakeResource::maxKick で頭打ち
	};
}

template<>
struct Engine::ECS::ComponentTraits<App::Component::WeaponRecoilComponent>
{
	static void Archive(Engine::Persistence::Archive& a_ar, void* a_pData)
	{
		App::Component::WeaponRecoilComponent& _comp = Engine::EditorField::RefValue<App::Component::WeaponRecoilComponent>(a_pData);
		a_ar.Field("shake", _comp.shake);
		a_ar.Field("kick", _comp.kick);
	}

	static void Edit(CompEditContext& a_context)
	{
		App::Component::WeaponRecoilComponent& _comp = Engine::EditorField::RefValue<App::Component::WeaponRecoilComponent>(a_context.pData);

		Engine::EditorField::Field("Shake", _comp.shake, 0.01f, 0.0f, 1.0f);
		Engine::EditorField::Tooltip("1発ごとにカメラの揺れへ足す量(0〜1)");
		Engine::EditorField::Field("Kick", _comp.kick, 0.01f, 0.0f, 10.0f, "%.2f deg");
		Engine::EditorField::Tooltip("1発ごとの視点の跳ね上げ(度)");
		Engine::EditorField::HelpText("プレイヤーの武器だけに効く");
	}
};
