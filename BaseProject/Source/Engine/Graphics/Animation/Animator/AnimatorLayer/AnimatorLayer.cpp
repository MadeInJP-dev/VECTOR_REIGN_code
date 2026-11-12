#include "AnimatorLayer.h"

#include "AnimatorGraph/AnimatorGraph.h"
#include "Engine/Resource/Data/Model/Model.h"

namespace Engine::Graphics::Animation
{
	//======================================================================================
	// OneShotClip
	//======================================================================================
	void OneShotClip::Archive(Persistence::Archive& a_ar)
	{
		Persistence::ArchiveSection _section(a_ar, "OneShotClip");

		a_ar.Field("animID", animID);
		a_ar.Field("triggerParamHash", triggerParamHash);
		a_ar.Field("speed", speed);
		a_ar.Field("fadeInTime", fadeInTime);
		a_ar.Field("fadeOutTime", fadeOutTime);
	}

	//======================================================================================
	// 生成・破棄
	//======================================================================================
	AnimatorLayer::AnimatorLayer()
		: m_upGraph(std::make_unique<AnimatorGraph>())
	{
	}

	// AnimatorGraph の完全型が要るので .cpp に置く
	AnimatorLayer::~AnimatorLayer() = default;

	//======================================================================================
	// 設定
	//======================================================================================
	void AnimatorLayer::SetBoneMask(const std::string& a_boneMaskName)
	{
		m_boneMaskName = a_boneMaskName;
		m_boneMaskHash = a_boneMaskName.empty() ? 0 : Core::String::ToHash(a_boneMaskName);
	}

	//======================================================================================
	// 参照の解決
	//======================================================================================
	void AnimatorLayer::ResolveAnimations(const Resource::Model& a_model)
	{
		m_upGraph->ResolveAnimations(a_model);
		m_oneShot.animHandle = a_model.GetAnimationHandleFromID(m_oneShot.animID);

		if (m_boneMaskHash != 0 && !a_model.FindBoneMask(m_boneMaskHash))
		{
			ENGINE_WARNING("[Animator] レイヤー %s のボーンレイヤー %s がモデルにありません(このレイヤーは効きません)", m_name.c_str(), m_boneMaskName.c_str());
		}
	}

	void AnimatorLayer::SyncAnimationIDs(const Resource::Model& a_model)
	{
		m_upGraph->SyncAnimationIDs(a_model);
		m_oneShot.animID = a_model.GetAnimationIDFromHandle(m_oneShot.animHandle);
	}

	void AnimatorLayer::ResolveParamIndices(const std::vector<AnimatorParam>& a_params)
	{
		m_upGraph->ResolveParamIndices(a_params);
	}

	void AnimatorLayer::RemoveParamReferences(UINT a_paramHash)
	{
		m_upGraph->RemoveParamReferences(a_paramHash);
		if (m_weightParamHash == a_paramHash) m_weightParamHash = 0;
		if (m_oneShot.triggerParamHash == a_paramHash) m_oneShot.triggerParamHash = 0;
	}

	void AnimatorLayer::ReplaceParamReferences(UINT a_oldHash, UINT a_newHash)
	{
		m_upGraph->ReplaceParamReferences(a_oldHash, a_newHash);
		if (m_weightParamHash == a_oldHash) m_weightParamHash = a_newHash;
		if (m_oneShot.triggerParamHash == a_oldHash) m_oneShot.triggerParamHash = a_newHash;
	}

	//======================================================================================
	// 保存
	//======================================================================================
	void AnimatorLayer::Archive(Persistence::Archive& a_ar)
	{
		Persistence::ArchiveSection _section(a_ar, "AnimatorLayer");

		a_ar.StringField("name", m_name);
		a_ar.StringField("boneMaskName", m_boneMaskName);
		a_ar.Field("blend", m_blend);
		a_ar.Field("weight", m_weight);
		a_ar.Field("weightParamHash", m_weightParamHash);
		a_ar.Field("kind", m_kind);

		if (a_ar.BeginGroup("graph"))
		{
			m_upGraph->Archive(a_ar);
			a_ar.EndGroup();
		}

		if (a_ar.BeginGroup("oneShot"))
		{
			m_oneShot.Archive(a_ar);
			a_ar.EndGroup();
		}

		if (a_ar.IsLoading())
		{
			SetBoneMask(m_boneMaskName);
		}
	}
}
