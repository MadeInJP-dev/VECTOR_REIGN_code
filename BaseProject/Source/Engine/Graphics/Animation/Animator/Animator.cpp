#include "Animator.h"

#include "AnimatorLayer/AnimatorGraph/AnimatorGraph.h"
#include "Engine/Resource/Data/Model/Model.h"
#include "Engine/Resource/Manager/ResourceManager/ResourceManager.h"

namespace Engine::Graphics::Animation
{
	namespace
	{
		/// <summary>
		/// 構成の版数を振る。アニメーターをまたいで重ならない値にする
		/// </summary>
		/// <remarks>
		/// アセットが読み直されて同じ場所に別の中身が入っても、インスタンスが前の版数と取り違えないように
		/// </remarks>
		/// <returns>新しい版数(0 は使わない)</returns>
		uint32_t IssueStructureVersion()
		{
			static std::atomic<uint32_t> s_counter = 0;
			return ++s_counter;
		}
	}

	//======================================================================================
	// 保存・参照の解決
	//======================================================================================
	void Animator::Archive(Persistence::Archive& a_ar)
	{
		Persistence::ArchiveSection _section(a_ar, "Animator");

		// 版を持たない古い形式は 0 のまま残るので見分けられる
		uint32_t _version = a_ar.IsSaving() ? FORMAT_VERSION : 0;
		a_ar.Field("formatVersion", _version);
		if (a_ar.IsLoading() && _version != FORMAT_VERSION)
		{
			ENGINE_ERROR("[Animator] 読めない形式です(版 %u、読めるのは %u)", _version, FORMAT_VERSION);
			Release();
			return;
		}

		a_ar.StringField("name", m_name);
		a_ar.GUIDField("modelGUID", m_modelGUID);

		// パラメーター
		size_t _paramSize = m_params.size();
		if (a_ar.BeginArray("params", _paramSize))
		{
			if (a_ar.IsLoading()) m_params.resize(_paramSize);

			for (size_t _i = 0; _i < _paramSize; ++_i)
			{
				if (a_ar.BeginObject(_i))
				{
					m_params[_i].Archive(a_ar);
					a_ar.EndObject();
				}
			}
			a_ar.EndArray();
		}
		else if (a_ar.IsLoading())
		{
			m_params.clear();
		}

		// 入力
		size_t _inputSize = m_inputs.size();
		if (a_ar.BeginArray("inputs", _inputSize))
		{
			if (a_ar.IsLoading()) m_inputs.resize(_inputSize);

			for (size_t _i = 0; _i < _inputSize; ++_i)
			{
				if (a_ar.BeginObject(_i))
				{
					m_inputs[_i].Archive(a_ar);
					a_ar.EndObject();
				}
			}
			a_ar.EndArray();
		}
		else if (a_ar.IsLoading())
		{
			m_inputs.clear();
		}

		// レイヤー
		size_t _layerSize = m_upLayers.size();
		if (a_ar.BeginArray("layers", _layerSize))
		{
			if (a_ar.IsLoading())
			{
				m_upLayers.clear();
				m_upLayers.reserve(_layerSize);
				for (size_t _i = 0; _i < _layerSize; ++_i)
				{
					m_upLayers.push_back(std::make_unique<AnimatorLayer>());
				}
			}

			for (size_t _i = 0; _i < _layerSize; ++_i)
			{
				if (a_ar.BeginObject(_i))
				{
					m_upLayers[_i]->Archive(a_ar);
					a_ar.EndObject();
				}
			}
			a_ar.EndArray();
		}
		else if (a_ar.IsLoading())
		{
			m_upLayers.clear();
		}

		// ポーズ処理(後から足した項目。区切りの末尾に置く)
		size_t _modifierSize = m_poseModifiers.size();
		if (a_ar.BeginArray("poseModifiers", _modifierSize))
		{
			if (a_ar.IsLoading()) m_poseModifiers.resize(_modifierSize);
			for (size_t _i = 0; _i < _modifierSize; ++_i)
			{
				if (a_ar.BeginObject(_i))
				{
					m_poseModifiers[_i].Archive(a_ar);
					a_ar.EndObject();
				}
			}
			a_ar.EndArray();
		}
		else if (a_ar.IsLoading())
		{
			m_poseModifiers.clear();
		}

		if (a_ar.IsLoading())
		{
			RebuildReferences();
			++m_loadCount;
		}
	}

	void Animator::ResolveReferences(Resource::ResourceManager& a_resourceManager)
	{
		m_modelHandle = a_resourceManager.LoadImmediate<Resource::Model>(m_modelGUID);

		const Resource::Model* _pModel = a_resourceManager.Get(m_modelHandle);
		if (!_pModel)
		{
			ENGINE_WARNING("[Animator] %s の参照モデルを読めませんでした", m_name.c_str());
			return;
		}

		for (auto& _upLayer : m_upLayers)
		{
			_upLayer->ResolveAnimations(*_pModel);
		}
		for (auto& _modifier : m_poseModifiers)
		{
			Animation::ResolvePoseModifierNodes(_modifier, *_pModel);
		}
	}

	void Animator::ResolvePoseModifierNodes(const Resource::ResourceManager& a_resourceManager)
	{
		const Resource::Model* _pModel = a_resourceManager.Get(m_modelHandle);
		if (!_pModel) return;

		for (auto& _modifier : m_poseModifiers)
		{
			Animation::ResolvePoseModifierNodes(_modifier, *_pModel);
		}
	}

	void Animator::SyncAnimationIDs(const Resource::ResourceManager& a_resourceManager)
	{
		const Resource::Model* _pModel = a_resourceManager.Get(m_modelHandle);
		if (!_pModel) return;

		for (auto& _upLayer : m_upLayers)
		{
			_upLayer->SyncAnimationIDs(*_pModel);
		}
	}

	void Animator::Release()
	{
		m_name.clear();
		m_modelGUID = {};
		m_modelHandle = {};
		m_upLayers.clear();
		m_params.clear();
		m_inputs.clear();
		m_poseModifiers.clear();
		m_structureVersion = IssueStructureVersion();
	}

	void Animator::ResolveParamIndices()
	{
		for (auto& _upLayer : m_upLayers)
		{
			_upLayer->ResolveParamIndices(m_params);
		}
	}

	void Animator::ResolveInputIndices()
	{
		for (auto& _modifier : m_poseModifiers)
		{
			ResolvePoseModifierInputs(_modifier, m_inputs);
		}
	}

	void Animator::RebuildReferences()
	{
		ResolveParamIndices();
		ResolveInputIndices();
		m_structureVersion = IssueStructureVersion();
	}

	//======================================================================================
	// レイヤー
	//======================================================================================
	AnimatorLayer& Animator::AddLayer(const std::string& a_name)
	{
		auto _upLayer = std::make_unique<AnimatorLayer>();
		_upLayer->SetName(a_name);

		AnimatorLayer& _layer = *_upLayer;
		m_upLayers.push_back(std::move(_upLayer));
		RebuildReferences();
		return _layer;
	}

	void Animator::RemoveLayer(size_t a_index)
	{
		if (a_index >= m_upLayers.size()) return;

		m_upLayers.erase(m_upLayers.begin() + a_index);
		RebuildReferences();
	}

	void Animator::MoveLayer(size_t a_fromIndex, size_t a_toIndex)
	{
		if (a_fromIndex >= m_upLayers.size() || a_toIndex >= m_upLayers.size() || a_fromIndex == a_toIndex) return;

		// 1つずつずらして、ほかのレイヤーの前後関係を保つ
		if (a_fromIndex < a_toIndex)
		{
			std::rotate(m_upLayers.begin() + a_fromIndex, m_upLayers.begin() + a_fromIndex + 1, m_upLayers.begin() + a_toIndex + 1);
		}
		else
		{
			std::rotate(m_upLayers.begin() + a_toIndex, m_upLayers.begin() + a_fromIndex, m_upLayers.begin() + a_fromIndex + 1);
		}
		RebuildReferences();
	}

	const AnimatorLayer* Animator::GetLayer(size_t a_index) const
	{
		return (a_index < m_upLayers.size()) ? m_upLayers[a_index].get() : nullptr;
	}

	AnimatorLayer* Animator::RefLayer(size_t a_index)
	{
		return (a_index < m_upLayers.size()) ? m_upLayers[a_index].get() : nullptr;
	}

	uint32_t Animator::FindLayerIndex(std::string_view a_name) const
	{
		for (size_t _i = 0; _i < m_upLayers.size(); ++_i)
		{
			if (m_upLayers[_i]->GetName() == a_name) return static_cast<uint32_t>(_i);
		}
		return ANIMATOR_INVALID_INDEX;
	}

	//======================================================================================
	// パラメーター
	//======================================================================================
	AnimatorParam& Animator::AddParam(const std::string& a_name, EParamType a_type)
	{
		AnimatorParam _param;
		_param.name = MakeUniqueParamName(a_name);
		_param.hash = Core::String::ToHash(_param.name);
		_param.type = a_type;

		m_params.push_back(std::move(_param));
		RebuildReferences();
		return m_params.back();
	}

	void Animator::RemoveParam(UINT a_hash)
	{
		const size_t _before = m_params.size();
		std::erase_if(m_params, [a_hash](const AnimatorParam& a_param) { return a_param.hash == a_hash; });
		if (m_params.size() == _before) return;

		for (auto& _upLayer : m_upLayers)
		{
			_upLayer->RemoveParamReferences(a_hash);
		}
		for (auto& _modifier : m_poseModifiers)
		{
			RemovePoseModifierParamReferences(_modifier, a_hash);
		}
		RebuildReferences();
	}

	bool Animator::RenameParam(UINT a_hash, const std::string& a_name)
	{
		const uint32_t _index = FindParamIndex(m_params, a_hash);
		if (_index == ANIMATOR_INVALID_INDEX) return false;

		const UINT _newHash = Core::String::ToHash(a_name);
		if (_newHash == a_hash) return true;
		if (FindParamIndex(m_params, _newHash) != ANIMATOR_INVALID_INDEX) return false;

		m_params[_index].name = a_name;
		m_params[_index].hash = _newHash;

		for (auto& _upLayer : m_upLayers)
		{
			_upLayer->ReplaceParamReferences(a_hash, _newHash);
		}
		for (auto& _modifier : m_poseModifiers)
		{
			ReplacePoseModifierParamReferences(_modifier, a_hash, _newHash);
		}
		RebuildReferences();
		return true;
	}

	AnimatorParam* Animator::RefParam(UINT a_hash)
	{
		const uint32_t _index = FindParamIndex(m_params, a_hash);
		return (_index != ANIMATOR_INVALID_INDEX) ? &m_params[_index] : nullptr;
	}

	//======================================================================================
	// 入力
	//======================================================================================
	bool Animator::AddInput(const std::string& a_name, EAnimatorInputType a_type)
	{
		if (m_inputs.size() >= ANIMATOR_MAX_INPUTS)
		{
			ENGINE_WARNING("[Animator] 入力は %u 個までです", ANIMATOR_MAX_INPUTS);
			return false;
		}

		AnimatorInputDef _input;
		_input.name = MakeUniqueInputName(a_name);
		_input.hash = Core::String::ToHash(_input.name);
		_input.type = a_type;

		m_inputs.push_back(std::move(_input));
		RebuildReferences();
		return true;
	}

	void Animator::RemoveInput(UINT a_hash)
	{
		const size_t _before = m_inputs.size();
		std::erase_if(m_inputs, [a_hash](const AnimatorInputDef& a_input) { return a_input.hash == a_hash; });
		if (m_inputs.size() == _before) return;

		for (auto& _modifier : m_poseModifiers)
		{
			ForEachPoseModifierInputRef(_modifier, [a_hash](const char*, EAnimatorInputType, AnimatorInputRef& a_rRef)
				{
					if (a_rRef.hash == a_hash) a_rRef.hash = 0;
				});
		}
		RebuildReferences();
	}

	bool Animator::RenameInput(UINT a_hash, const std::string& a_name)
	{
		const uint32_t _index = FindInputIndex(a_hash);
		if (_index == ANIMATOR_INVALID_INDEX) return false;

		const UINT _newHash = Core::String::ToHash(a_name);
		if (_newHash == a_hash) return true;
		if (FindInputIndex(_newHash) != ANIMATOR_INVALID_INDEX) return false;

		m_inputs[_index].name = a_name;
		m_inputs[_index].hash = _newHash;

		for (auto& _modifier : m_poseModifiers)
		{
			ForEachPoseModifierInputRef(_modifier, [a_hash, _newHash](const char*, EAnimatorInputType, AnimatorInputRef& a_rRef)
				{
					if (a_rRef.hash == a_hash) a_rRef.hash = _newHash;
				});
		}
		RebuildReferences();
		return true;
	}

	void Animator::SetInputType(UINT a_hash, EAnimatorInputType a_type)
	{
		const uint32_t _index = FindInputIndex(a_hash);
		if (_index == ANIMATOR_INVALID_INDEX || m_inputs[_index].type == a_type) return;

		m_inputs[_index].type = a_type;
		RebuildReferences();
	}

	//======================================================================================
	// 実行
	//======================================================================================
	void Animator::InitParamSet(ParamSet& a_rParamSet) const
	{
		Animation::InitParamSet(m_params, a_rParamSet);
	}

	uint32_t Animator::EvaluateTransition(size_t a_layerIndex, uint32_t a_currentIndex, ParamSet& a_rParamSet, float a_normalizedTime, float* a_pOutBlendDuration) const
	{
		const AnimatorLayer* _pLayer = GetLayer(a_layerIndex);
		if (!_pLayer || _pLayer->GetKind() != ELayerKind::StateGraph) return a_currentIndex;

		return _pLayer->GetGraph().EvaluateTransition(a_currentIndex, m_params, a_rParamSet, a_normalizedTime, a_pOutBlendDuration);
	}

	//======================================================================================
	// 内部
	//======================================================================================
	std::string Animator::MakeUniqueParamName(const std::string& a_name) const
	{
		const std::string _baseName = a_name.empty() ? std::string("Param") : a_name;
		if (FindParamIndex(m_params, Core::String::ToHash(_baseName)) == ANIMATOR_INVALID_INDEX) return _baseName;

		for (int _number = 1; ; ++_number)
		{
			std::string _candidate = _baseName + "_" + std::to_string(_number);
			if (FindParamIndex(m_params, Core::String::ToHash(_candidate)) == ANIMATOR_INVALID_INDEX) return _candidate;
		}
	}

	std::string Animator::MakeUniqueInputName(const std::string& a_name) const
	{
		const std::string _baseName = a_name.empty() ? std::string("Input") : a_name;
		if (FindInputIndex(Core::String::ToHash(_baseName)) == ANIMATOR_INVALID_INDEX) return _baseName;

		for (int _number = 1; ; ++_number)
		{
			std::string _candidate = _baseName + "_" + std::to_string(_number);
			if (FindInputIndex(Core::String::ToHash(_candidate)) == ANIMATOR_INVALID_INDEX) return _candidate;
		}
	}
}
