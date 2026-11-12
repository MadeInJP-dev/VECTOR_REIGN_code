#pragma once
//==========================================================================================
// ポーズ処理の計算
//
// 旧 AdditivePoseSystem / LowerBodyTurnSystem / StancePoseSystem の計算を、そのままの式で移したもの。
// ECS を知らず、入力(AnimatorInput)・設定・状態・ローカルのポーズだけを受け取る。
// dt が 0 のときは状態が進まない(バネも補間も止まる)が、ポーズへは今の状態で掛ける。
//==========================================================================================
#include "PoseModifier.h"
#include "AnimatorInput.h"

namespace Engine::Resource { class Model; }

namespace Engine::Graphics::Animation
{
	/// <summary>
	/// ポーズ処理を掛けるのに要るもの
	/// </summary>
	struct PoseModifierContext
	{
		const AnimatorInput* pInput = nullptr;					// ECS からの入力
		const Resource::Model* pModel = nullptr;				// 参照モデル(ノードの親子とバインドポーズ)
		const std::vector<AnimatorParam>* pParams = nullptr;	// パラメーターの定義(効きのパラメーターの既定値)
		const ParamSet* pParamSet = nullptr;					// パラメーターの値
		float dt = 0.0f;										// 経過時間(秒)
		float stateAdditiveWeight = 1.0f;						// ステートごとの加算の効き(基本レイヤーの今のノード)
	};

	/// <summary>
	/// ポーズ処理の列を並び順に掛ける(ローカルのポーズを書き換える)
	/// </summary>
	/// <remarks>
	/// 状態の数や種類が設定と合わないもの(編集の直後など)は、始めの状態に作り直してから掛ける
	/// </remarks>
	/// <param name="a_modifiers">ポーズ処理の列</param>
	/// <param name="a_rStates">ポーズ処理ごとの状態(列と同じ並び)</param>
	/// <param name="a_ctx">入力など</param>
	/// <param name="a_rPose">ローカルを書き換えるポーズ(モデルのノードと同じ並び)</param>
	void ApplyPoseModifiers(
		std::span<const PoseModifier> a_modifiers,
		std::vector<PoseModifierState>& a_rStates,
		const PoseModifierContext& a_ctx,
		std::span<Resource::NodePoseMatrix> a_rPose);
}
