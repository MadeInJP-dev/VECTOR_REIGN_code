#pragma once

namespace Engine::ECS { class World; }

namespace App::System
{
	/// <summary>
	/// メインカメラ(TPS)の依頼から、モデルのフェード係数(ModelComponent::fade)を寄せるシステム。
	/// 依頼を作るのは TPSCameraCollisionSystem(手前の障害物・カメラに近い自機)。依頼の無いモデルは 1 へ戻す。
	/// 実際に画素を捨てるのは GBuffer / ZPre のピクセルシェーダー(アルファディザー)
	/// </summary>
	class ModelFadeSystem
	{
	public:

		static void Init(Engine::ECS::World& a_world);
	};
}
