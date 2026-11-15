#pragma once

namespace Engine::ECS { class World; }

namespace App::System
{
	//==========================================================================================
	// MissileLaunchFeedbackSystem
	//
	// 肩の武器(MissileFireComponent)がこのフレームに撃った1発ごとの手応えを出す。
	//
	// ・発射炎 : 銃口(MuzzleComponent)の muzzleEffect を、武器自身の再生枠で最後に撃った位置・向きから
	//   頭から出し直す(手の武器の MuzzleFlashSystem と同じ形。エンティティは出さないので取り残されない)。
	// ・カメラの揺れ : プレイヤー(PlayerControlTag を持つ本体)が撃ったときだけ、撃った数 × launchShake を足す。
	// ・撃った数と位置は MissileFireSystem が runtimeData に残す。PostUpdate でその後に読む。
	// ・エフェクトの Play を直接呼び、共有のリソースへ足すのでメインスレッドで回す。
	//==========================================================================================
	class MissileLaunchFeedbackSystem
	{
	public:

		/// <summary>
		/// システムを登録する
		/// </summary>
		/// <param name="a_world">ワールド</param>
		static void Init(Engine::ECS::World& a_world);
	};
}
