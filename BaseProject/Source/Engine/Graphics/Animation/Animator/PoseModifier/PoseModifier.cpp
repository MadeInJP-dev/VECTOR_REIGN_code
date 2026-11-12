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
		a_ar.Field("leanNormalDeg", leanNormalDeg);
		a_ar.Field("leanBoostDeg", leanBoostDeg);
		a_ar.Field("leanDashDeg", leanDashDeg);
		a_ar.Field("leanFullSpeed", leanFullSpeed);
		a_ar.Field("leanStiffness", leanStiffness);
		a_ar.Field("leanDamping", leanDamping);
	}

	void LowerBodyTurnSettings::Archive(Persistence::Archive& a_ar)
	{
		Persistence::ArchiveSection _section(a_ar, "LowerBodyTurn");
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
