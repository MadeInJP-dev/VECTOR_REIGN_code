#pragma once

namespace App::Component
{
	//==========================================================================================
	// EffectPlayRequestComponent
	//
	// エフェクトを再生させたいか。制御側のシステム(Thruster / Ballistic / MuzzleFlash など)が書き、
	// EffectUpdateSystem が立ち上がり・立ち下がりで再生と停止をする。
	//
	// ・アセット参照・進行状態とは型を分けてある。同じ型だと、要求を出すだけの側まで
	//   進行状態の書き手とぶつかるため。
	// ・EffectAssetComponent の必須コンポーネントなので、プレハブに書かなくても付く。保存しない
	//   (生成時の値は EffectFixupSystem が playOnStart から入れる)。
	//==========================================================================================
	struct EffectPlayRequestComponent
	{
		bool isPlay = false;	// 再生させたいか
	};
}

template<>
struct Engine::ECS::ComponentTraits<App::Component::EffectPlayRequestComponent>
{
	static void Edit(CompEditContext& a_context)
	{
		App::Component::EffectPlayRequestComponent& _comp = Engine::EditorField::RefValue<App::Component::EffectPlayRequestComponent>(a_context.pData);
		Engine::EditorField::Field("IsPlay", _comp.isPlay);
	}
};
