#include "PoseModifier.h"

#include "Engine/Resource/Data/Model/Model.h"

namespace Engine::Graphics::Animation
{
	namespace
	{
		/// <summary>
		/// 要素が Archive(ar) を持つ配列を保存・読み込みする
		/// </summary>
		/// <typeparam name="T">要素の型</typeparam>
		/// <param name="a_ar">保存先・読み込み元</param>
		/// <param name="a_name">配列の名前</param>
		/// <param name="a_rVec">配列</param>
		template<typename T>
		void ArchiveVector(Persistence::Archive& a_ar, const char* a_name, std::vector<T>& a_rVec)
		{
			size_t _size = a_rVec.size();
			if (a_ar.BeginArray(a_name, _size))
			{
				if (a_ar.IsLoading()) a_rVec.resize(_size);
				for (size_t _i = 0; _i < _size; ++_i)
				{
					if (a_ar.BeginObject(_i))
					{
						a_rVec[_i].Archive(a_ar);
						a_ar.EndObject();
					}
				}
				a_ar.EndArray();
			}
			else if (a_ar.IsLoading())
			{
				a_rVec.clear();
			}
		}

		/// <summary>入力の参照を保存・読み込みする(名前のハッシュだけ)</summary>
		/// <param name="a_ar">保存先・読み込み元</param>
		/// <param name="a_name">項目名</param>
		/// <param name="a_rRef">参照</param>
		void ArchiveInputRef(Persistence::Archive& a_ar, const char* a_name, AnimatorInputRef& a_rRef)
		{
			a_ar.Field(a_name, a_rRef.hash);
			if (a_ar.IsLoading()) a_rRef.index = ANIMATOR_INVALID_INDEX;
		}

		/// <summary>名前のハッシュからノード番号を引く</summary>
		/// <param name="a_nodes">モデルのノード</param>
		/// <param name="a_name">ノード名</param>
		/// <returns>番号。無ければ -1(空の名前も -1)</returns>
		int FindNodeIndexByName(const std::vector<Resource::Node>& a_nodes, const std::string& a_name)
		{
			if (a_name.empty()) return -1;
			const UINT _hash = Core::String::ToHash(a_name);
			for (size_t _i = 0; _i < a_nodes.size(); ++_i)
			{
				if (a_nodes[_i].nodeNameHash == _hash) return static_cast<int>(_i);
			}
			ENGINE_WARNING("[PoseModifier] ノード %s がモデルにありません", a_name.c_str());
			return -1;
		}
	}

	//======================================================================================
	// 保存・読み込み
	//======================================================================================
	void AdditivePoseSettings::Bone::Archive(Persistence::Archive& a_ar)
	{
		Persistence::ArchiveSection _section(a_ar, "AdditiveBone");
		a_ar.StringField("nodeName", nodeName);
		a_ar.Field("channel", channel);
		a_ar.Field("share", share);
		a_ar.Field("axisScale", axisScale);
	}

	void AdditivePoseSettings::Archive(Persistence::Archive& a_ar)
	{
		Persistence::ArchiveSection _section(a_ar, "AdditivePose");
		ArchiveVector(a_ar, "bones", bones);
		ArchiveInputRef(a_ar, "bodyRotationInput", bodyRotationInput);
		ArchiveInputRef(a_ar, "aimRotationInput", aimRotationInput);
		ArchiveInputRef(a_ar, "velocityInput", velocityInput);
		ArchiveInputRef(a_ar, "isAirInput", isAirInput);
		ArchiveInputRef(a_ar, "leanLevelInput", leanLevelInput);
		a_ar.Field("masterWeight", masterWeight);
		a_ar.Field("yawLimitDeg", yawLimitDeg);
		a_ar.Field("pitchLimitDeg", pitchLimitDeg);
		a_ar.Field("followRate", followRate);
		a_ar.Field("lagStiffness", lagStiffness);
		a_ar.Field("lagDamping", lagDamping);
		a_ar.Field("lagScale", lagScale);
		a_ar.Field("lagLimitDeg", lagLimitDeg);
		a_ar.Field("lagArmScale", lagArmScale);
		a_ar.Field("lagLegScale", lagLegScale);
		a_ar.Field("airBlendRate", airBlendRate);
		a_ar.VectorField("leanLevelDegs", leanLevelDegs);
		a_ar.Field("leanFullSpeed", leanFullSpeed);
		a_ar.Field("leanStiffness", leanStiffness);
		a_ar.Field("leanDamping", leanDamping);
	}

	void LowerBodyTurnSettings::Archive(Persistence::Archive& a_ar)
	{
		Persistence::ArchiveSection _section(a_ar, "LowerBodyTurn");
		ArchiveInputRef(a_ar, "bodyRotationInput", bodyRotationInput);
		ArchiveInputRef(a_ar, "moveVelocityInput", moveVelocityInput);
		ArchiveInputRef(a_ar, "isAirInput", isAirInput);
		a_ar.StringField("pivotNodeName", pivotNodeName);
		a_ar.StringField("counterNodeName", counterNodeName);
		a_ar.Field("turnRate", turnRate);
		a_ar.Field("minMoveSpeed", minMoveSpeed);
	}

	void FixedPoseSettings::Bone::Archive(Persistence::Archive& a_ar)
	{
		Persistence::ArchiveSection _section(a_ar, "FixedPoseBone");
		a_ar.StringField("nodeName", nodeName);
		a_ar.Field("rotationDeg", rotationDeg);
		a_ar.Field("offset", offset);
	}

	void FixedPoseSettings::Archive(Persistence::Archive& a_ar)
	{
		Persistence::ArchiveSection _section(a_ar, "FixedPose");
		ArchiveVector(a_ar, "bones", bones);
		a_ar.Field("weight", weight);
		a_ar.Field("weightParamHash", weightParamHash);
		a_ar.Field("blendRate", blendRate);
	}

	void PoseModifier::Archive(Persistence::Archive& a_ar)
	{
		Persistence::ArchiveSection _section(a_ar, "PoseModifier");
		a_ar.StringField("name", name);
		a_ar.Field("isEnabled", isEnabled);

		// 種類は variant の番号で保存する。読み込みでは、その番号の種類を作ってから中身を読む
		uint32_t _typeIndex = static_cast<uint32_t>(settings.index());
		a_ar.Field("type", _typeIndex);
		if (a_ar.IsLoading())
		{
			switch (_typeIndex)
			{
			case 0: settings.emplace<AdditivePoseSettings>(); break;
			case 1: settings.emplace<LowerBodyTurnSettings>(); break;
			case 2: settings.emplace<FixedPoseSettings>(); break;
			default:
				ENGINE_ERROR("[PoseModifier] 知らない種類です(%u)", _typeIndex);
				return;
			}
		}

		if (a_ar.BeginGroup("settings"))
		{
			std::visit([&a_ar](auto& a_rSettings) { a_rSettings.Archive(a_ar); }, settings);
			a_ar.EndGroup();
		}
	}

	//======================================================================================
	// 種類・状態
	//======================================================================================
	const char* GetPoseModifierTypeName(const PoseModifierSettings& a_settings)
	{
		struct Visitor
		{
			const char* operator()(const AdditivePoseSettings&) const { return "AdditivePose"; }
			const char* operator()(const LowerBodyTurnSettings&) const { return "LowerBodyTurn"; }
			const char* operator()(const FixedPoseSettings&) const { return "FixedPose"; }
		};
		return std::visit(Visitor{}, a_settings);
	}

	PoseModifierState CreatePoseModifierState(const PoseModifier& a_modifier)
	{
		struct Visitor
		{
			PoseModifierState operator()(const AdditivePoseSettings&) const { return AdditivePoseState{}; }
			PoseModifierState operator()(const LowerBodyTurnSettings&) const { return LowerBodyTurnState{}; }
			PoseModifierState operator()(const FixedPoseSettings&) const { return FixedPoseState{}; }
		};
		return std::visit(Visitor{}, a_modifier.settings);
	}

	//======================================================================================
	// 参照の解決
	//======================================================================================
	void ResolvePoseModifierNodes(PoseModifier& a_rModifier, const Resource::Model& a_model)
	{
		const auto& _nodes = a_model.GetOriginalNodeVec();

		struct Visitor
		{
			const std::vector<Resource::Node>& nodes;

			void operator()(AdditivePoseSettings& a_rSettings) const
			{
				for (auto& _bone : a_rSettings.bones) _bone.nodeIndex = FindNodeIndexByName(nodes, _bone.nodeName);
			}
			void operator()(LowerBodyTurnSettings& a_rSettings) const
			{
				a_rSettings.pivotNodeIndex = FindNodeIndexByName(nodes, a_rSettings.pivotNodeName);
				a_rSettings.counterNodeIndex = FindNodeIndexByName(nodes, a_rSettings.counterNodeName);
			}
			void operator()(FixedPoseSettings& a_rSettings) const
			{
				for (auto& _bone : a_rSettings.bones) _bone.nodeIndex = FindNodeIndexByName(nodes, _bone.nodeName);
			}
		};
		std::visit(Visitor{ _nodes }, a_rModifier.settings);
	}

	void ForEachPoseModifierInputRef(PoseModifier& a_rModifier, const std::function<void(const char*, EAnimatorInputType, AnimatorInputRef&)>& a_func)
	{
		struct Visitor
		{
			const std::function<void(const char*, EAnimatorInputType, AnimatorInputRef&)>& func;

			void operator()(AdditivePoseSettings& a_rSettings) const
			{
				func("Body Rotation", EAnimatorInputType::Quaternion, a_rSettings.bodyRotationInput);
				func("Aim Rotation", EAnimatorInputType::Quaternion, a_rSettings.aimRotationInput);
				func("Velocity", EAnimatorInputType::Vector3, a_rSettings.velocityInput);
				func("Is Air", EAnimatorInputType::Bool, a_rSettings.isAirInput);
				func("Lean Level", EAnimatorInputType::Float, a_rSettings.leanLevelInput);
			}
			void operator()(LowerBodyTurnSettings& a_rSettings) const
			{
				func("Body Rotation", EAnimatorInputType::Quaternion, a_rSettings.bodyRotationInput);
				func("Move Velocity", EAnimatorInputType::Vector3, a_rSettings.moveVelocityInput);
				func("Is Air", EAnimatorInputType::Bool, a_rSettings.isAirInput);
			}
			void operator()(FixedPoseSettings& /*a_rSettings*/) const {}
		};
		std::visit(Visitor{ a_func }, a_rModifier.settings);
	}

	void ResolvePoseModifierInputs(PoseModifier& a_rModifier, const std::vector<AnimatorInputDef>& a_inputs)
	{
		const std::string& _modifierName = a_rModifier.name;
		ForEachPoseModifierInputRef(a_rModifier, [&a_inputs, &_modifierName](const char* a_label, EAnimatorInputType a_type, AnimatorInputRef& a_rRef)
			{
				a_rRef.index = FindInputIndex(a_inputs, a_rRef.hash);
				if (a_rRef.index == ANIMATOR_INVALID_INDEX) return;

				const AnimatorInputDef& _def = a_inputs[a_rRef.index];
				if (_def.type != a_type)
				{
					// 型が違う入力は読まない(枠の中身の並びが違うため)
					ENGINE_WARNING("[PoseModifier] %s の %s は %s の入力を指していますが、%s は %s です",
						_modifierName.c_str(), a_label, GetAnimatorInputTypeName(a_type), _def.name.c_str(), GetAnimatorInputTypeName(_def.type));
					a_rRef.index = ANIMATOR_INVALID_INDEX;
				}
				else if (a_rRef.index >= ANIMATOR_MAX_INPUTS)
				{
					ENGINE_WARNING("[PoseModifier] 入力 %s は枠(%u 個)の外なので読みません", _def.name.c_str(), ANIMATOR_MAX_INPUTS);
					a_rRef.index = ANIMATOR_INVALID_INDEX;
				}
			});
	}

	void RemovePoseModifierParamReferences(PoseModifier& a_rModifier, UINT a_paramHash)
	{
		if (auto* _pFixed = std::get_if<FixedPoseSettings>(&a_rModifier.settings))
		{
			if (_pFixed->weightParamHash == a_paramHash) _pFixed->weightParamHash = 0;
		}
	}

	void ReplacePoseModifierParamReferences(PoseModifier& a_rModifier, UINT a_oldHash, UINT a_newHash)
	{
		if (auto* _pFixed = std::get_if<FixedPoseSettings>(&a_rModifier.settings))
		{
			if (_pFixed->weightParamHash == a_oldHash) _pFixed->weightParamHash = a_newHash;
		}
	}
}
