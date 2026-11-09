#pragma once

#include "Engine/ECS/System/ISystem.h"

namespace App::System
{
	/// <summary>
	/// ブーストの状態からサウンドを鳴らすシステム
	///
	/// 機体自身に付けたエフェクト(BoostAudio など)を、ブーストしている間だけ再生する。
	/// ・始動音 : OnPlay の単発パーツ
	/// ・継続音 : OnPlay のループパーツ
	/// ・終了音 : OnStop の単発パーツ
	///
	/// 鳴らす音はエフェクトアセットのサウンドパーツとしてエディターから設定する。
	/// </summary>
	class BoostSoundSystem : public Engine::ECS::ISystem
	{
	public:


		void Init(Engine::ECS::World& a_world) override;
	};
}
