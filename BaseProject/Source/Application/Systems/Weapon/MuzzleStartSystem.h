#pragma once
namespace Engine::ECS { class World; }

namespace App::System
{
	//==========================================================================================
	// MuzzleStartSystem
	//
	// 武器が出てきたとき(Start)に、銃口ノードの名前ハッシュからモデルのノード番号を引く。
	//
	// マズルフラッシュの再生枠はここでは足さない。Start の最中に足した枠は
	// エフェクトの解決(PostDeserialize)を通らないので、銃口の必須コンポーネントとして最初から付け、
	// 中身は MuzzleEffectFixupSystem が書く
	//==========================================================================================
	class MuzzleStartSystem
	{
	public:
		static void Init(Engine::ECS::World& a_world);
	};
}
