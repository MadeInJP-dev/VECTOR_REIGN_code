#pragma once

#include "Engine/EditorField/EditorField.h"

namespace App::Component
{
	//==========================================================================================
	// DroneFlightComponent
	//
	// 飛ぶ敵(ドローン)の飛び方を持つ。DroneFlightSystem が進める。
	//
	// ・地上を歩く敵と違い、上下も自分で動く。戦闘中は相手の足元からの高さを保つので、
	//   相手が飛べば追って上がり、降りれば下がる。地面より下へは行かない。
	// ・止まらない。移動入力が無いときは相手のまわりを回り、間を置いて向きを変える。
	// ・向きはこの部品を持つものだけ DroneFlightSystem が書く(FaceTargetSystem / LookAroundSystem は除外)。
	//   機首を相手へ向け、動く向きへ傾き、ふわふわ揺れる。モデルに骨が無いので体ごと動かす。
	//
	// 実際の左右の速さは MoveIntent × MovementParamsComponent.moveSpeed(EnemyMovementSystem)。
	//==========================================================================================
	struct DroneFlightComponent
	{
		// ---- 高さ(保存される) ----
		float heightMin      = -2.0f;	// 相手の足元から保つ高さの下限(m)。個体ごとに範囲から選ぶ
		float heightMax      = 14.0f;	// 相手の足元から保つ高さの上限(m)
		float heightInterval = 5.0f;	// 高さを選び直す間隔(秒)。0 なら選び直さない
		float groundClearance = 6.0f;	// 地面から空ける高さ(m)
		float lookAheadTime  = 1.0f;	// この秒数ぶん先の地面も見て、丘の手前から上がる
		float climbSpeed     = 40.0f;	// 上下の最高速度(m/秒)
		float climbAccel     = 80.0f;	// 上下の加速度(m/秒^2)

		// ---- 周回(保存される) ----
		float orbitThrottle = 0.5f;		// 相手のまわりを回るスロットル(0..1)
		float orbitFlipMin  = 2.5f;		// 回る向きを変えるまでの最短(秒)
		float orbitFlipMax  = 6.0f;		// 回る向きを変えるまでの最長(秒)

		// ---- 味方との間隔(保存される) ----
		float separationRadius   = 18.0f;	// この距離より近い味方から離れる(m)
		float separationThrottle = 0.6f;	// 離れるスロットル(0..1)

		// ---- 姿勢(保存される) ----
		float pitchToTarget = 0.7f;		// 機首を相手へ向ける割合(0 : 水平のまま / 1 : まっすぐ向ける)
		float tiltPerSpeed  = 0.7f;		// 速さ 1m/秒あたりの傾き(度)
		float maxTiltDeg    = 30.0f;	// 傾きの上限(度)
		float attitudeRate  = 6.0f;		// 姿勢が目標へ寄る速さ(1秒あたりの補間強度)

		// ---- 揺れ(保存される) ----
		float bobAmplitude = 0.8f;		// 上下の揺れ幅(m)
		float bobPeriod    = 2.6f;		// 上下の揺れの周期(秒)
		float wobbleDeg    = 3.5f;		// 姿勢の揺れ幅(度)
		float wobblePeriod = 1.9f;		// 姿勢の揺れの周期(秒)

		// ---- 状態(保存しない) ----
		bool  isStarted    = false;		// 個体ごとのばらつきを選んだか
		bool  hasGround    = false;		// 地面の高さが取れたか
		float groundY      = 0.0f;		// 足元と進む先の地面の高いほう
		float groundTimer  = 0.0f;		// 次に地面を調べるまで(秒)
		float height       = 0.0f;		// 今保とうとしている高さ(相手の足元から)
		float heightTimer  = 0.0f;		// 高さを選び直すまで(秒)
		float orbitSign    = 1.0f;		// 回る向き(+1 / -1)
		float orbitTimer   = 0.0f;		// 回る向きを変えるまで(秒)
		float verticalSpeed = 0.0f;		// 今の上下の速さ(m/秒)
		float time         = 0.0f;		// 揺れの経過時間(秒)
		float phase        = 0.0f;		// 揺れの位相(個体ごとにずらす。ラジアン)
		float yaw          = 0.0f;		// 今の向き(ラジアン)
		float pitch        = 0.0f;
		float roll         = 0.0f;
	};
}

template<>
struct Engine::ECS::ComponentTraits<App::Component::DroneFlightComponent>
{
	static void Archive(Engine::Persistence::Archive& a_ar, void* a_pData)
	{
		App::Component::DroneFlightComponent& _comp = Engine::EditorField::RefValue<App::Component::DroneFlightComponent>(a_pData);
		a_ar.Field("heightMin", _comp.heightMin);
		a_ar.Field("heightMax", _comp.heightMax);
		a_ar.Field("heightInterval", _comp.heightInterval);
		a_ar.Field("groundClearance", _comp.groundClearance);
		a_ar.Field("lookAheadTime", _comp.lookAheadTime);
		a_ar.Field("climbSpeed", _comp.climbSpeed);
		a_ar.Field("climbAccel", _comp.climbAccel);
		a_ar.Field("orbitThrottle", _comp.orbitThrottle);
		a_ar.Field("orbitFlipMin", _comp.orbitFlipMin);
		a_ar.Field("orbitFlipMax", _comp.orbitFlipMax);
		a_ar.Field("separationRadius", _comp.separationRadius);
		a_ar.Field("separationThrottle", _comp.separationThrottle);
		a_ar.Field("pitchToTarget", _comp.pitchToTarget);
		a_ar.Field("tiltPerSpeed", _comp.tiltPerSpeed);
		a_ar.Field("maxTiltDeg", _comp.maxTiltDeg);
		a_ar.Field("attitudeRate", _comp.attitudeRate);
		a_ar.Field("bobAmplitude", _comp.bobAmplitude);
		a_ar.Field("bobPeriod", _comp.bobPeriod);
		a_ar.Field("wobbleDeg", _comp.wobbleDeg);
		a_ar.Field("wobblePeriod", _comp.wobblePeriod);
	}

	static void Edit(CompEditContext& a_context)
	{
		App::Component::DroneFlightComponent& _comp = Engine::EditorField::RefValue<App::Component::DroneFlightComponent>(a_context.pData);

		Engine::EditorField::Header("Height");
		Engine::EditorField::Field("HeightMin", _comp.heightMin, 0.5f);
		Engine::EditorField::Field("HeightMax", _comp.heightMax, 0.5f);
		Engine::EditorField::Field("HeightInterval", _comp.heightInterval, 0.1f, 0.0f);
		Engine::EditorField::Field("GroundClearance", _comp.groundClearance, 0.5f, 0.0f);
		Engine::EditorField::Field("LookAheadTime", _comp.lookAheadTime, 0.1f, 0.0f);
		Engine::EditorField::Field("ClimbSpeed", _comp.climbSpeed, 0.5f, 0.0f);
		Engine::EditorField::Field("ClimbAccel", _comp.climbAccel, 0.5f, 0.0f);

		Engine::EditorField::Header("Orbit");
		Engine::EditorField::Field("OrbitThrottle", _comp.orbitThrottle, 0.01f, 0.0f, 1.0f);
		Engine::EditorField::Field("OrbitFlipMin", _comp.orbitFlipMin, 0.1f, 0.0f);
		Engine::EditorField::Field("OrbitFlipMax", _comp.orbitFlipMax, 0.1f, 0.0f);
		Engine::EditorField::Field("SeparationRadius", _comp.separationRadius, 0.5f, 0.0f);
		Engine::EditorField::Field("SeparationThrottle", _comp.separationThrottle, 0.01f, 0.0f, 1.0f);

		Engine::EditorField::Header("Attitude");
		Engine::EditorField::Field("PitchToTarget", _comp.pitchToTarget, 0.01f, 0.0f, 1.0f);
		Engine::EditorField::Field("TiltPerSpeed", _comp.tiltPerSpeed, 0.01f, 0.0f);
		Engine::EditorField::Field("MaxTiltDeg", _comp.maxTiltDeg, 0.5f, 0.0f, 80.0f);
		Engine::EditorField::Field("AttitudeRate", _comp.attitudeRate, 0.1f, 0.0f);

		Engine::EditorField::Header("Wobble");
		Engine::EditorField::Field("BobAmplitude", _comp.bobAmplitude, 0.05f, 0.0f);
		Engine::EditorField::Field("BobPeriod", _comp.bobPeriod, 0.1f, 0.0f);
		Engine::EditorField::Field("WobbleDeg", _comp.wobbleDeg, 0.1f, 0.0f);
		Engine::EditorField::Field("WobblePeriod", _comp.wobblePeriod, 0.1f, 0.0f);

		Engine::EditorField::Line();
		Engine::EditorField::Value("Height", "%.1f", _comp.height);
		Engine::EditorField::Value("GroundY", "%.1f", _comp.groundY);
		Engine::EditorField::Value("VerticalSpeed", "%.1f", _comp.verticalSpeed);
	}
};
