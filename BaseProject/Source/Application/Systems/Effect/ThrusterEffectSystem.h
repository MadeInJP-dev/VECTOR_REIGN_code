#pragma once

namespace Engine::ECS { class World; }

namespace App::System
{
	//==========================================================================================
	// ThrusterEffectSystem
	//
	// アーマードコア風の移動スラスター演出。
	// プレイヤーの移動状態(移動入力 / 速度 / ブースト)から、
	// AttachmentSlotsComponent が指すブースター子エンティティの
	// エフェクトの再生(EffectPlayRequestComponent.isPlay)を切り替え、噴射を出す。
	//
	// スラスターは2系統に分けて点火する(ACらしい多段推進):
	//   - 脚ブースター     : 通常移動・上昇時のメイン推進
	//   - 肩ブースター     : ブースト時のアフターバーナー
	//
	// 実際の噴射はブースター子の EffectAssetComponent(EffectUpdateSystem / EffectDrawSystem)が行うため、
	// パーティクルは「プレイヤーに付随したアタッチメントエンティティ」から出る。
	//==========================================================================================
	class ThrusterEffectSystem
	{
	public:

		static void Init(Engine::ECS::World& a_world);
	};
}
