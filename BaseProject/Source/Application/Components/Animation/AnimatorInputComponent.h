#pragma once

#include "Engine/ECS/World/World.h"
#include "Engine/Graphics/Animation/Animator/PoseModifier/AnimatorInput.h"

namespace App::Component
{
	//==========================================================================================
	// アニメーターへ書く入力の名前(ゲームの意味づけ)
	//
	// アニメーターの入力の定義と名前で突き合わせ、同じ名前・同じ型の入力があれば書く。
	// 足すときは末尾へ足し、AnimatorInputSystem の名前の表と書き込みも足す
	//==========================================================================================
	enum class EAnimatorInputSlot : uint8_t
	{
		BodyRotation = 0,	// Quaternion : 機体(上半身)のワールドの向き
		AimRotation,		// Quaternion : 狙う向き(視点角。ロック中は自分 → 相手の向き)
		Velocity,			// Vector3 : 実速度(加減速を持たない機体は目標速度)
		MoveVelocity,		// Vector3 : 目標速度(脚を向ける向き)
		IsAir,				// Bool : 空中か(接地していない・チャージダッシュ中)
		LeanLevel,			// Float : 前のめりの段階(0 : 通常 / 1 : ブースト / 2 : チャージダッシュ)

		Count
	};

	//==========================================================================================
	// AnimatorInputComponent
	//
	// アニメーターのポーズ処理へ渡す入力。保存しない。
	// AnimatorInputSystem が毎フレーム機体の状態から書き、アニメーターが読む。
	// AnimatorComponent の必須コンポーネントなので、プレハブに書かなくても付く。
	// 値は AnimatorComponent の編集欄に、アニメーターの入力の定義の名前で出す。
	//==========================================================================================
	struct AnimatorInputComponent
	{
		Engine::Graphics::Animation::AnimatorInput input = {};

		// 名前ごとの書き込み先の枠の番号(アニメーターの構成の版数が変わったら引き直す)
		std::array<uint32_t, static_cast<size_t>(EAnimatorInputSlot::Count)> slotIndices = {};
		uint32_t mappedStructureVersion = 0;		// 0 はまだ引いていない(版数は 1 から振られる)
	};
}
