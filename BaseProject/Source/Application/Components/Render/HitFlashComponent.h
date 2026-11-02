#pragma once

#include "Engine/EditorField/EditorField.h"

namespace App::Component
{
	//==========================================================================================
	// HitFlashComponent
	//
	// 体力が減ったフレームに、モデル(ModelComponent)を一瞬白く光らせる。弾が当たった手応え。
	//
	// ・被弾は HealthComponent の体力が前のフレームより減ったことで見る(HitDamageEffect と同じ)。
	// ・光らせるのは同じエンティティの ModelComponent の flashEmissive(実行中の値)。
	//   プレハブの発光(emissiveColor / emissiveIntensity)には触らないので、元に戻す手間が無い。
	// ・体力の必須コンポーネントなので、プレハブに書かなくても付く。
	//   プレイヤー(PlayerControllTag を持つもの)は光らせない(被弾は画面効果で見せている)。
	// ・書くのは HitFlashSystem。
	//==========================================================================================
	struct HitFlashComponent
	{
		// ---- 光り方(保存する) ----
		Math::Vector3 color = { 1.0f, 0.92f, 0.8f };	// 光の色(0〜1)
		float intensity = 4.0f;							// 光った瞬間の強さ
		float duration = 0.1f;							// 消えきるまでの秒数

		// ---- ランタイム(保存しない) ----
		float prevHealth = -1.0f;	// 前のフレームの体力(負ならまだ見ていない)
		float weight = 0.0f;		// 今の光り具合(0〜1)
	};
}

template<>
struct Engine::ECS::ComponentTraits<App::Component::HitFlashComponent>
{
	static void Archive(Engine::Persistence::Archive& a_ar, void* a_pData)
	{
		App::Component::HitFlashComponent& _comp = Engine::EditorField::RefValue<App::Component::HitFlashComponent>(a_pData);
		a_ar.Field("color", _comp.color);
		a_ar.Field("intensity", _comp.intensity);
		a_ar.Field("duration", _comp.duration);
	}

	static void Edit(CompEditContext& a_context)
	{
		App::Component::HitFlashComponent& _comp = Engine::EditorField::RefValue<App::Component::HitFlashComponent>(a_context.pData);

		Engine::EditorField::ColorField("Color", _comp.color);
		Engine::EditorField::Field("Intensity", _comp.intensity, 0.1f, 0.0f, 100.0f);
		Engine::EditorField::Field("Duration", _comp.duration, 0.01f, 0.01f, 2.0f, "%.2f s");
		Engine::EditorField::HelpText("Weight : %.2f", _comp.weight);
	}
};
