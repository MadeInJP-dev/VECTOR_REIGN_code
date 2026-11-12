#pragma once

#include "../../../AnimatorParam.h"

namespace Engine::Graphics::Animation
{
	/// <summary>
	/// 比較演算子
	/// </summary>
	enum class ECompareOp
	{
		None,			// 未設定(常に満たさない)
		Greater,		// より大きい
		Less,			// 未満
		Equal,			// 等しい
		NotEqual,		// 等しくない
		True,			// 真
		False			// 偽
	};

	//===========================================
	// 一つの遷移矢印が持つ比較条件
	//===========================================
	struct TransitionCondition
	{
		UINT paramHash = 0;						// パラメータ名ハッシュ
		ECompareOp op = ECompareOp::None;		// 比較演算子
		bool isOneAnimated = false;				// 遷移してから一回アニメーションしたら変わる条件だったら

		// 比較する閾値
		float thresholdFloat = 0.0f;	// Float のとき
		int thresholdInt = 0;			// Int のとき(Bool / Trigger は op の True / False で見る)

		// 読み込み時に解決する値(保存しない)
		uint32_t paramIndex = ANIMATOR_INVALID_INDEX;	// パラメーターの定義の番号

		/// <summary>
		/// 保存・読み込み
		/// </summary>
		/// <param name="a_ar">保存先・読み込み元</param>
		void Archive(Persistence::Archive& a_ar);
	};

	//===========================================
	// ノード間の遷移矢印
	//
	// 遷移元ノードの outArrows に値で入る。GUID は持たない。
	// 外から矢印を指すものが無く、並び順そのものが優先度(先に条件を満たしたものが勝つ)になるため。
	//===========================================
	struct TransitionArrow
	{
		Core::GUID dstNodeGUID = {};	// 遷移先

		// すべての遷移条件 : すべて満たしたら遷移。空の矢印は遷移しない
		std::vector<TransitionCondition> conditions = {};

		// 遷移時間 : アニメーションブレンドに使用する(秒)
		float blendDuration = 0.0f;

		// 読み込み時に解決する値(保存しない)
		uint32_t dstNodeIndex = ANIMATOR_INVALID_INDEX;	// 遷移先ノードの番号

		/// <summary>
		/// 保存・読み込み
		/// </summary>
		/// <param name="a_ar">保存先・読み込み元</param>
		void Archive(Persistence::Archive& a_ar);
	};

	/// <summary>
	/// 条件を1つ評価する
	/// </summary>
	/// <remarks>
	/// paramIndex が古い(定義の並びが変わった)ときは、ハッシュが一致しないので満たさない扱いにする。
	/// 編集中に参照の作り直しが漏れても、落ちずに遷移しないだけで済むように
	/// </remarks>
	/// <param name="a_condition">条件</param>
	/// <param name="a_params">パラメーターの定義</param>
	/// <param name="a_paramSet">パラメーターの値</param>
	/// <returns>満たしていれば true</returns>
	bool IsConditionMet(const TransitionCondition& a_condition, const std::vector<AnimatorParam>& a_params, const ParamSet& a_paramSet);

	/// <summary>
	/// 矢印の条件をすべて満たすか
	/// </summary>
	/// <param name="a_arrow">矢印</param>
	/// <param name="a_params">パラメーターの定義</param>
	/// <param name="a_paramSet">パラメーターの値</param>
	/// <returns>条件が1つ以上あり、すべて満たしていれば true</returns>
	bool IsArrowSatisfied(const TransitionArrow& a_arrow, const std::vector<AnimatorParam>& a_params, const ParamSet& a_paramSet);

	/// <summary>
	/// 矢印の条件に使われた Trigger を false に戻す
	/// </summary>
	/// <param name="a_arrow">遷移に使った矢印</param>
	/// <param name="a_params">パラメーターの定義</param>
	/// <param name="a_rParamSet">パラメーターの値</param>
	void ConsumeTriggers(const TransitionArrow& a_arrow, const std::vector<AnimatorParam>& a_params, ParamSet& a_rParamSet);
}
