#include "TransitionArrow.h"

namespace Engine::Graphics::Animation
{
	namespace
	{
		/// <summary>
		/// 条件が指す定義を引く。番号が古ければ nullptr
		/// </summary>
		/// <param name="a_condition">条件</param>
		/// <param name="a_params">パラメーターの定義</param>
		/// <returns>定義。無いときや番号が古いときは nullptr</returns>
		const AnimatorParam* FindConditionParam(const TransitionCondition& a_condition, const std::vector<AnimatorParam>& a_params)
		{
			if (a_condition.paramIndex >= a_params.size()) return nullptr;

			const AnimatorParam& _param = a_params[a_condition.paramIndex];
			return (_param.hash == a_condition.paramHash) ? &_param : nullptr;
		}

		/// <summary>
		/// 数値を比較する
		/// </summary>
		/// <typeparam name="T">float か int</typeparam>
		/// <param name="a_op">比較演算子</param>
		/// <param name="a_value">今の値</param>
		/// <param name="a_threshold">閾値</param>
		/// <returns>満たしていれば true。数値に使えない演算子は false</returns>
		template<typename T>
		bool CompareNumber(ECompareOp a_op, T a_value, T a_threshold)
		{
			switch (a_op)
			{
			case ECompareOp::Greater:	return a_value > a_threshold;
			case ECompareOp::Less:		return a_value < a_threshold;
			case ECompareOp::Equal:		return a_value == a_threshold;
			case ECompareOp::NotEqual:	return a_value != a_threshold;
			default:					return false;
			}
		}
	}

	//======================================================================================
	// 保存・読み込み
	//======================================================================================
	void TransitionCondition::Archive(Persistence::Archive& a_ar)
	{
		Persistence::ArchiveSection _section(a_ar, "TransitionCondition");

		a_ar.Field("paramHash", paramHash);
		a_ar.Field("op", op);
		a_ar.Field("thresholdFloat", thresholdFloat);
		a_ar.Field("thresholdInt", thresholdInt);
	}

	void TransitionArrow::Archive(Persistence::Archive& a_ar)
	{
		Persistence::ArchiveSection _section(a_ar, "TransitionArrow");

		a_ar.GUIDField("dstNodeGUID", dstNodeGUID);
		a_ar.Field("blendDuration", blendDuration);
		a_ar.Field("hasExitTime", hasExitTime);
		a_ar.Field("exitTime", exitTime);

		size_t _size = conditions.size();
		if (a_ar.BeginArray("conditions", _size))
		{
			if (a_ar.IsLoading()) conditions.resize(_size);

			for (size_t _i = 0; _i < _size; ++_i)
			{
				if (a_ar.BeginObject(_i))
				{
					conditions[_i].Archive(a_ar);
					a_ar.EndObject();
				}
			}
			a_ar.EndArray();
		}
		else if (a_ar.IsLoading())
		{
			conditions.clear();
		}
	}

	//======================================================================================
	// 評価
	//
	// 旧 StateGraph::EvaluateTransition と同じ判定。
	// 違うのは、値が無いときに箱へ既定値を書き足さず、既定値を読むだけにしたところ
	// (評価中にマップへ要素を増やさないため)。
	//======================================================================================
	bool IsConditionMet(const TransitionCondition& a_condition, const std::vector<AnimatorParam>& a_params, const ParamSet& a_paramSet)
	{
		const AnimatorParam* _pParam = FindConditionParam(a_condition, a_params);
		if (!_pParam) return false;

		switch (_pParam->type)
		{
		case EParamType::Float:
			return CompareNumber(a_condition.op, a_paramSet.GetFloat(a_condition.paramHash, _pParam->defaultFloat), a_condition.thresholdFloat);

		case EParamType::Int:
			return CompareNumber(a_condition.op, a_paramSet.GetInt(a_condition.paramHash, _pParam->defaultInt), a_condition.thresholdInt);

		case EParamType::Bool:
		case EParamType::Trigger:
		{
			const bool _value = a_paramSet.GetBool(a_condition.paramHash, _pParam->defaultBool);

			// Equal / NotEqual は旧データとの互換で True / False と同じに扱う
			switch (a_condition.op)
			{
			case ECompareOp::True:
			case ECompareOp::Equal:		return _value;
			case ECompareOp::False:
			case ECompareOp::NotEqual:	return !_value;
			default:					return false;
			}
		}
		}
		return false;
	}

	bool IsArrowSatisfied(const TransitionArrow& a_arrow, const std::vector<AnimatorParam>& a_params, const ParamSet& a_paramSet, float a_normalizedTime)
	{
		if (a_arrow.hasExitTime)
		{
			if (a_normalizedTime < a_arrow.exitTime) return false;
		}
		else if (a_arrow.conditions.empty())
		{
			// 終了時間も条件も無い矢印は遷移しない(旧仕様のまま)
			return false;
		}

		for (const auto& _condition : a_arrow.conditions)
		{
			if (!IsConditionMet(_condition, a_params, a_paramSet)) return false;
		}
		return true;
	}

	void ConsumeTriggers(const TransitionArrow& a_arrow, const std::vector<AnimatorParam>& a_params, ParamSet& a_rParamSet)
	{
		for (const auto& _condition : a_arrow.conditions)
		{
			const AnimatorParam* _pParam = FindConditionParam(_condition, a_params);
			if (_pParam && _pParam->type == EParamType::Trigger)
			{
				a_rParamSet.boolParams[_condition.paramHash] = false;
			}
		}
	}
}
