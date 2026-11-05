#pragma once

#include "Engine/EditorField/EditorField.h"

namespace App::Component
{
	//==========================================================================================
	// WeaponAccuracyComponent
	//
	// 手持ちの武器の弾のばらつきと、敵が撃つときの先読み。WeaponMuzzleSystem が使う。
	//
	// ・持っていない武器はまっすぐ飛ぶ(今までどおり)。
	// ・ばらつきは射程と組で武器の性格になる。射程は弾の LifeTimeComponent(速さ × 寿命)が決める。
	//   遠くの的には広がって当たらない武器と、遠くまで届く精密な武器に分けられる。
	// ・leadRatio は狙点を持たない撃ち手(敵)だけが使う。相手の速さと弾が届く時間から先を狙う。
	//   プレイヤーの武器はレティクルへ撃つので見ない。
	//==========================================================================================
	struct WeaponAccuracyComponent
	{
		float spreadDeg = 0.0f;		// ばらつきの半角(度)。この円錐の中へ散る
		float leadRatio = 0.0f;		// 先読みの割合(0 : 今いる所 / 1 : 等速で動いたら当たる所)
	};
}

template<>
struct Engine::ECS::ComponentTraits<App::Component::WeaponAccuracyComponent>
{
	static void Archive(Engine::Persistence::Archive& a_ar, void* a_pData)
	{
		App::Component::WeaponAccuracyComponent& _comp = Engine::EditorField::RefValue<App::Component::WeaponAccuracyComponent>(a_pData);
		a_ar.Field("spreadDeg", _comp.spreadDeg);
		a_ar.Field("leadRatio", _comp.leadRatio);
	}

	static void Edit(CompEditContext& a_context)
	{
		App::Component::WeaponAccuracyComponent& _comp = Engine::EditorField::RefValue<App::Component::WeaponAccuracyComponent>(a_context.pData);

		Engine::EditorField::Field("SpreadDeg", _comp.spreadDeg, 0.01f, 0.0f, 45.0f);
		Engine::EditorField::Tooltip("ばらつきの半角(度)");

		Engine::EditorField::Field("LeadRatio", _comp.leadRatio, 0.01f, 0.0f, 1.0f);
		Engine::EditorField::Tooltip("敵が撃つときの先読みの割合。プレイヤーの武器では使わない");
	}
};
