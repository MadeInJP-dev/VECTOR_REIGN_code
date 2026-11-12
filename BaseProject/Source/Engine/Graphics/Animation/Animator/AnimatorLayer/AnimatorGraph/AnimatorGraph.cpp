#include "AnimatorGraph.h"

#include "Engine/Resource/Data/Model/Model.h"

namespace Engine::Graphics::Animation
{
	//======================================================================================
	// 遷移評価
	//======================================================================================
	uint32_t AnimatorGraph::EvaluateTransition(uint32_t a_currentIndex, const std::vector<AnimatorParam>& a_params, ParamSet& a_rParamSet, float a_normalizedTime, float* a_pOutBlendDuration) const
	{
		if (a_currentIndex >= m_nodes.size()) return a_currentIndex;

		for (const auto& _arrow : m_nodes[a_currentIndex].outArrows)
		{
			if (_arrow.dstNodeIndex >= m_nodes.size()) continue;
			if (!IsArrowSatisfied(_arrow, a_params, a_rParamSet, a_normalizedTime)) continue;

			ConsumeTriggers(_arrow, a_params, a_rParamSet);
			if (a_pOutBlendDuration) *a_pOutBlendDuration = _arrow.blendDuration;
			return _arrow.dstNodeIndex;
		}

		return a_currentIndex;
	}

	//======================================================================================
	// ノード操作
	//======================================================================================
	AnimatorNode& AnimatorGraph::AddNode(const std::string& a_name)
	{
		AnimatorNode _node;
		_node.guid.Create();
		_node.name = MakeUniqueNodeName(a_name);
		_node.nameHash = Core::String::ToHash(_node.name);

		if (!m_startNodeGUID.IsValid())
		{
			m_startNodeGUID = _node.guid;
		}

		m_nodes.push_back(std::move(_node));
		RebuildNodeIndices();
		return m_nodes.back();
	}

	void AnimatorGraph::RemoveNode(const Core::GUID& a_guid)
	{
		const uint32_t _index = FindNodeIndex(a_guid);
		if (_index == ANIMATOR_INVALID_INDEX) return;

		m_nodes.erase(m_nodes.begin() + _index);

		// このノードへ入る矢印を消す
		for (auto& _node : m_nodes)
		{
			std::erase_if(_node.outArrows, [&a_guid](const TransitionArrow& a_arrow) { return a_arrow.dstNodeGUID == a_guid; });
		}

		if (m_startNodeGUID == a_guid)
		{
			m_startNodeGUID = m_nodes.empty() ? Core::GUID{} : m_nodes.front().guid;
		}

		RebuildNodeIndices();
	}

	bool AnimatorGraph::RenameNode(const Core::GUID& a_guid, const std::string& a_name)
	{
		const uint32_t _index = FindNodeIndex(a_guid);
		if (_index == ANIMATOR_INVALID_INDEX) return false;

		const UINT _newHash = Core::String::ToHash(a_name);
		const uint32_t _sameNameIndex = FindNodeIndexByName(_newHash);
		if (_sameNameIndex != ANIMATOR_INVALID_INDEX && _sameNameIndex != _index) return false;

		m_nodes[_index].name = a_name;
		m_nodes[_index].nameHash = _newHash;
		RebuildNodeIndices();
		return true;
	}

	void AnimatorGraph::SetStartNode(const Core::GUID& a_guid)
	{
		const uint32_t _index = FindNodeIndex(a_guid);
		if (_index == ANIMATOR_INVALID_INDEX) return;

		m_startNodeGUID = a_guid;
		m_startNodeIndex = _index;
	}

	//======================================================================================
	// 矢印操作
	//======================================================================================
	TransitionArrow* AnimatorGraph::AddArrow(const Core::GUID& a_srcGUID, const Core::GUID& a_dstGUID)
	{
		const uint32_t _srcIndex = FindNodeIndex(a_srcGUID);
		const uint32_t _dstIndex = FindNodeIndex(a_dstGUID);
		if (_srcIndex == ANIMATOR_INVALID_INDEX || _dstIndex == ANIMATOR_INVALID_INDEX) return nullptr;

		TransitionArrow _arrow;
		_arrow.dstNodeGUID = a_dstGUID;
		_arrow.dstNodeIndex = _dstIndex;

		auto& _arrows = m_nodes[_srcIndex].outArrows;
		_arrows.push_back(std::move(_arrow));
		return &_arrows.back();
	}

	void AnimatorGraph::RemoveArrow(const Core::GUID& a_srcGUID, size_t a_arrowIndex)
	{
		AnimatorNode* _pNode = RefNode(FindNodeIndex(a_srcGUID));
		if (!_pNode || a_arrowIndex >= _pNode->outArrows.size()) return;

		_pNode->outArrows.erase(_pNode->outArrows.begin() + a_arrowIndex);
	}

	void AnimatorGraph::MoveArrow(const Core::GUID& a_srcGUID, size_t a_fromIndex, size_t a_toIndex)
	{
		AnimatorNode* _pNode = RefNode(FindNodeIndex(a_srcGUID));
		if (!_pNode) return;

		auto& _arrows = _pNode->outArrows;
		if (a_fromIndex >= _arrows.size() || a_toIndex >= _arrows.size() || a_fromIndex == a_toIndex) return;

		// 1つずつずらして、ほかの矢印の前後関係を保つ
		if (a_fromIndex < a_toIndex)
		{
			std::rotate(_arrows.begin() + a_fromIndex, _arrows.begin() + a_fromIndex + 1, _arrows.begin() + a_toIndex + 1);
		}
		else
		{
			std::rotate(_arrows.begin() + a_toIndex, _arrows.begin() + a_fromIndex, _arrows.begin() + a_fromIndex + 1);
		}
	}

	//======================================================================================
	// パラメーターの参照
	//======================================================================================
	void AnimatorGraph::RemoveParamReferences(UINT a_paramHash)
	{
		for (auto& _node : m_nodes)
		{
			for (auto& _arrow : _node.outArrows)
			{
				std::erase_if(_arrow.conditions, [a_paramHash](const TransitionCondition& a_condition) { return a_condition.paramHash == a_paramHash; });
			}
		}
	}

	void AnimatorGraph::ReplaceParamReferences(UINT a_oldHash, UINT a_newHash)
	{
		for (auto& _node : m_nodes)
		{
			for (auto& _arrow : _node.outArrows)
			{
				for (auto& _condition : _arrow.conditions)
				{
					if (_condition.paramHash == a_oldHash) _condition.paramHash = a_newHash;
				}
			}
		}
	}

	void AnimatorGraph::ResolveParamIndices(const std::vector<AnimatorParam>& a_params)
	{
		for (auto& _node : m_nodes)
		{
			for (auto& _arrow : _node.outArrows)
			{
				for (auto& _condition : _arrow.conditions)
				{
					_condition.paramIndex = FindParamIndex(a_params, _condition.paramHash);
				}
			}
		}
	}

	//======================================================================================
	// アニメーションの参照
	//======================================================================================
	void AnimatorGraph::ResolveAnimations(const Resource::Model& a_model)
	{
		for (auto& _node : m_nodes)
		{
			_node.animHandle = a_model.GetAnimationHandleFromID(_node.animID);
		}
	}

	void AnimatorGraph::SyncAnimationIDs(const Resource::Model& a_model)
	{
		for (auto& _node : m_nodes)
		{
			_node.animID = a_model.GetAnimationIDFromHandle(_node.animHandle);
		}
	}

	//======================================================================================
	// 取得
	//======================================================================================
	uint32_t AnimatorGraph::FindNodeIndex(const Core::GUID& a_guid) const
	{
		auto _it = m_guidToIndex.find(a_guid);
		return (_it != m_guidToIndex.end()) ? _it->second : ANIMATOR_INVALID_INDEX;
	}

	uint32_t AnimatorGraph::FindNodeIndexByName(UINT a_nameHash) const
	{
		auto _it = m_nameToIndex.find(a_nameHash);
		return (_it != m_nameToIndex.end()) ? _it->second : ANIMATOR_INVALID_INDEX;
	}

	const AnimatorNode* AnimatorGraph::GetNode(uint32_t a_index) const
	{
		return (a_index < m_nodes.size()) ? &m_nodes[a_index] : nullptr;
	}

	AnimatorNode* AnimatorGraph::RefNode(uint32_t a_index)
	{
		return (a_index < m_nodes.size()) ? &m_nodes[a_index] : nullptr;
	}

	//======================================================================================
	// 保存
	//======================================================================================
	void AnimatorGraph::Archive(Persistence::Archive& a_ar)
	{
		Persistence::ArchiveSection _section(a_ar, "AnimatorGraph");

		a_ar.GUIDField("startNodeGUID", m_startNodeGUID);

		size_t _size = m_nodes.size();
		if (a_ar.BeginArray("nodes", _size))
		{
			if (a_ar.IsLoading()) m_nodes.resize(_size);

			for (size_t _i = 0; _i < _size; ++_i)
			{
				if (a_ar.BeginObject(_i))
				{
					m_nodes[_i].Archive(a_ar);
					a_ar.EndObject();
				}
			}
			a_ar.EndArray();
		}
		else if (a_ar.IsLoading())
		{
			m_nodes.clear();
		}

		if (a_ar.IsLoading())
		{
			RebuildNodeIndices();
		}
	}

	void AnimatorGraph::Clear()
	{
		m_startNodeGUID = {};
		m_nodes.clear();
		RebuildNodeIndices();
	}

	//======================================================================================
	// 内部
	//======================================================================================
	void AnimatorGraph::RebuildNodeIndices()
	{
		m_guidToIndex.clear();
		m_nameToIndex.clear();

		for (uint32_t _i = 0; _i < m_nodes.size(); ++_i)
		{
			m_guidToIndex[m_nodes[_i].guid] = _i;
			m_nameToIndex[m_nodes[_i].nameHash] = _i;
		}

		for (auto& _node : m_nodes)
		{
			const size_t _before = _node.outArrows.size();
			std::erase_if(_node.outArrows, [this](const TransitionArrow& a_arrow) { return !m_guidToIndex.contains(a_arrow.dstNodeGUID); });
			if (_node.outArrows.size() != _before)
			{
				ENGINE_WARNING("[Animator] ノード %s から、遷移先の無い矢印を %zu 本消しました", _node.name.c_str(), _before - _node.outArrows.size());
			}

			for (auto& _arrow : _node.outArrows)
			{
				_arrow.dstNodeIndex = m_guidToIndex[_arrow.dstNodeGUID];
			}
		}

		// 開始ステートが見つからなければ先頭へ(古いデータや手で消したとき)
		m_startNodeIndex = FindNodeIndex(m_startNodeGUID);
		if (m_startNodeIndex == ANIMATOR_INVALID_INDEX && !m_nodes.empty())
		{
			m_startNodeGUID = m_nodes.front().guid;
			m_startNodeIndex = 0;
		}
	}

	std::string AnimatorGraph::MakeUniqueNodeName(const std::string& a_name) const
	{
		const std::string _baseName = a_name.empty() ? std::string("State") : a_name;
		if (FindNodeIndexByName(Core::String::ToHash(_baseName)) == ANIMATOR_INVALID_INDEX) return _baseName;

		for (int _number = 1; ; ++_number)
		{
			std::string _candidate = _baseName + "_" + std::to_string(_number);
			if (FindNodeIndexByName(Core::String::ToHash(_candidate)) == ANIMATOR_INVALID_INDEX) return _candidate;
		}
	}
}
