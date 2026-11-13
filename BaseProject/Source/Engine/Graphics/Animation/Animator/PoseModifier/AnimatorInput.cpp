#include "AnimatorInput.h"

namespace Engine::Graphics::Animation
{
	const char* GetAnimatorInputTypeName(EAnimatorInputType a_type)
	{
		switch (a_type)
		{
		case EAnimatorInputType::Float:			return "Float";
		case EAnimatorInputType::Bool:			return "Bool";
		case EAnimatorInputType::Vector3:		return "Vector3";
		case EAnimatorInputType::Quaternion:	return "Quaternion";
		}
		return "?";
	}

	void AnimatorInputDef::Archive(Persistence::Archive& a_ar)
	{
		Persistence::ArchiveSection _section(a_ar, "AnimatorInputDef");

		a_ar.StringField("name", name);
		a_ar.Field("type", type);

		if (a_ar.IsLoading())
		{
			hash = Core::String::ToHash(name);
		}
	}

	uint32_t FindInputIndex(const std::vector<AnimatorInputDef>& a_inputs, UINT a_hash)
	{
		if (a_hash == 0) return ANIMATOR_INVALID_INDEX;
		for (size_t _i = 0; _i < a_inputs.size(); ++_i)
		{
			if (a_inputs[_i].hash == a_hash) return static_cast<uint32_t>(_i);
		}
		return ANIMATOR_INVALID_INDEX;
	}
}
