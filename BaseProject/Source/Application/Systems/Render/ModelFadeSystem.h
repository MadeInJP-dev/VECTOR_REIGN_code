#pragma once

#include "Engine/ECS/System/ISystem.h"

namespace App::System
{
	// メインカメラ(TPS)の依頼から、モデルのフェード係数(ModelComponent::fade)を寄せるシステム。
	// 依頼を作るのは TPSSystem(手前の障害物・カメラに近い自機)。依頼の無いモデルは 1 へ戻す。
	// 実際に画素を捨てるのは GBuffer / ZPre のピクセルシェーダー(アルファディザー)
	class ModelFadeSystem : public Engine::ECS::ISystem
	{
	public:

		void Init(Engine::ECS::World& a_world) override;
	};
}
