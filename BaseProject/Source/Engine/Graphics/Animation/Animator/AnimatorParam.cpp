#include "AnimatorParam.h"

namespace Engine::Graphics::Animation
{
	//======================================================================================
	// AnimatorParam
	//======================================================================================
	void AnimatorParam::Archive(Persistence::Archive& a_ar)
	{
		Persistence::ArchiveSection _section(a_ar, "AnimatorParam");

		a_ar.StringField("name", name);
		a_ar.Field("type", type);
		a_ar.Field("defaultFloat", defaultFloat);
		a_ar.Field("defaultInt", defaultInt);
		a_ar.Field("defaultBool", defaultBool);

		if (a_ar.IsLoading())
		{
			hash = Core::String::ToHash(name);
		}
	}

	//======================================================================================
	// ParamSet
	//======================================================================================
	float ParamSet::GetFloat(UINT a_hash, float a_default) const
	{
		auto _it = floatParams.find(a_hash);
		return (_it != floatParams.end()) ? _it->second : a_default;
	}

	int ParamSet::GetInt(UINT a_hash, int a_default) const
	{
		auto _it = intParams.find(a_hash);
		return (_it != intParams.end()) ? _it->second : a_default;
	}

	bool ParamSet::GetBool(UINT a_hash, bool a_default) const
	{
		auto _it = boolParams.find(a_hash);
		return (_it != boolParams.end()) ? _it->second : a_default;
	}

	//======================================================================================
	// 定義から値の箱を作る
	//======================================================================================
	void InitParamSet(const std::vector<AnimatorParam>& a_params, ParamSet& a_rParamSet)
	{
		a_rParamSet.floatParams.clear();
		a_rParamSet.intParams.clear();
		a_rParamSet.boolParams.clear();

		for (const auto& _param : a_params)
		{
			switch (_param.type)
			{
			case EParamType::Float:		a_rParamSet.floatParams[_param.hash] = _param.defaultFloat;	break;
			case EParamType::Int:		a_rParamSet.intParams[_param.hash] = _param.defaultInt;		break;
			case EParamType::Bool:		a_rParamSet.boolParams[_param.hash] = _param.defaultBool;	break;
			case EParamType::Trigger:	a_rParamSet.boolParams[_param.hash] = false;				break;	// トリガーは立っていない状態から
			}
		}
	}

	uint32_t FindParamIndex(const std::vector<AnimatorParam>& a_params, UINT a_hash)
	{
		for (size_t _i = 0; _i < a_params.size(); ++_i)
		{
			if (a_params[_i].hash == a_hash) return static_cast<uint32_t>(_i);
		}
		return ANIMATOR_INVALID_INDEX;
	}
}
