#pragma once

namespace Engine::Graphics::Animation
{
	//===========================================
	// AnimatorInput
	//
	// ECS から毎フレーム渡す、ポーズの計算に使う連続値(App の AnimatorInputSystem が書く)。
	// ステートの条件に使う ParamSet とは分け、ハッシュを引かない型付きの値にしている。
	// 持っていないものの既定値は「地上・止まっている・ロックしていない」。
	//===========================================
	struct AnimatorInput
	{
		//-------------------------------------------
		// 機体
		//-------------------------------------------

		Math::Quaternion bodyRotation = Math::Quaternion::Identity();	// 機体(上半身)のワールドの向き
		Math::Vector3 bodyPosition = {};								// 機体のワールドの位置

		//-------------------------------------------
		// 照準
		//-------------------------------------------

		float lookYawDeg = 0.0f;		// 視点の水平角(度)
		float lookPitchDeg = 0.0f;		// 視点の仰角(度)
		bool isLocked = false;			// ロック中か(ロック中は視点角ではなく「自分 → 相手」の向きで狙う)
		Math::Vector3 lockedPosition = {};	// ロック相手のワールドの位置

		//-------------------------------------------
		// 移動
		//-------------------------------------------

		Math::Vector3 desiredVelocity = {};		// 目標速度(ワールド)
		bool hasActualVelocity = false;			// 実速度を持つか(加減速を持つ機体)
		Math::Vector3 actualVelocity = {};		// 実速度(ワールド)

		//-------------------------------------------
		// 状態
		//-------------------------------------------

		bool hasGroundState = false;	// 接地判定を持つか(持たないものは地上として扱う)
		bool isGround = true;			// 接地しているか
		bool isChargeDashing = false;	// チャージダッシュ中か
		bool isBoost = false;			// ブースト中か(押し続けている間と、踏み込みの初動が残っている間)
	};
}
