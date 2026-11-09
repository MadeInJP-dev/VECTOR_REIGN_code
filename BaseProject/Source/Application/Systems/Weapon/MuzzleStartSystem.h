#pragma once
#include "Engine/ECS/System/ISystem.h"

namespace App::System
{
	//==========================================================================================
	// MuzzleStartSystem
	//
	// 武器が出てきたとき(Start)に、銃口ノードの名前ハッシュからモデルのノード番号を引く。(旧 GunStateStartSystem)
	//
	// マズルフラッシュの再生枠は、以前はここで足していた。Start の最中に足した枠は
	// エフェクトの解決(PostDeserialize)を通らないので、今は銃口の必須コンポーネントとして最初から付け、
	// 中身は MuzzleEffectFixupSystem が書く
	//==========================================================================================
	class MuzzleStartSystem : public Engine::ECS::ISystem
	{
	public:
		void Init(Engine::ECS::World& a_world) override;
	};
}
