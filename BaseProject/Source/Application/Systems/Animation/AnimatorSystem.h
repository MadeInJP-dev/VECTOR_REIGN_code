#pragma once

namespace Engine::ECS { class World; }

namespace App::System
{
	/// <summary>
	/// アニメーターのインスタンスを1フレーム進める
	/// (ステート遷移・クリップ・レイヤーの合成・ポーズ処理・world・ボーン行列)。
	/// 処理はインスタンスにあり、ここはチャンクを回して呼ぶだけ。
	///
	/// ・指す設計図が変わった・構成が変わったインスタンスは、進める前にメインスレッドで作り直す
	/// ・1体のインスタンスに触るのはそのチャンクを回すワーカーだけなので、ロックはしない
	/// </summary>
	class AnimatorSystem
	{
	public:

		/// <summary>システムを登録する</summary>
		/// <param name="a_world">登録先のワールド</param>
		static void Init(Engine::ECS::World& a_world);
	};
}
