#include "AnimatorLegacyConvert.h"

#include "../Animator.h"
#include "../AnimatorLayer/AnimatorGraph/AnimatorGraph.h"
#include "Engine/Resource/Data/AnimatorAsset/AnimatorAsset.h"
#include "Engine/Resource/Data/Model/Model.h"
#include "Engine/Resource/Manager/ResourceManager/ResourceManager.h"
#include "Engine/Resource/Manager/AssetDatabase/AssetDatabase.h"
#include "AnimatorIO.h"

namespace Engine::Graphics::Animation::AnimatorLegacyConvert
{
	namespace
	{
		using LegacyGraph = Resource::AnimatorAsset::Graph;

		/// <summary>旧パラメーターの型を新しい型へ写す</summary>
		/// <param name="a_type">旧の型</param>
		/// <returns>新しい型</returns>
		EParamType ConvertParamType(StateGraph::EParamType a_type)
		{
			switch (a_type)
			{
			case StateGraph::EParamType::Float:		return EParamType::Float;
			case StateGraph::EParamType::Int:		return EParamType::Int;
			case StateGraph::EParamType::Bool:		return EParamType::Bool;
			case StateGraph::EParamType::Trigger:	return EParamType::Trigger;
			}
			return EParamType::Float;
		}

		/// <summary>旧の比較演算子を新しい演算子へ写す(新しい方は先頭に None がある)</summary>
		/// <param name="a_op">旧の演算子</param>
		/// <returns>新しい演算子</returns>
		ECompareOp ConvertCompareOp(StateGraph::ECompareOp a_op)
		{
			switch (a_op)
			{
			case StateGraph::ECompareOp::Greater:	return ECompareOp::Greater;
			case StateGraph::ECompareOp::Less:		return ECompareOp::Less;
			case StateGraph::ECompareOp::Equal:		return ECompareOp::Equal;
			case StateGraph::ECompareOp::NotEqual:	return ECompareOp::NotEqual;
			case StateGraph::ECompareOp::True:		return ECompareOp::True;
			case StateGraph::ECompareOp::False:		return ECompareOp::False;
			}
			return ECompareOp::None;
		}

		/// <summary>
		/// 旧アセットのパラメーターの定義を足す。同じ名前がもうあれば足さない(先に足した側の定義を使う)
		/// </summary>
		/// <param name="a_graph">旧アセットのグラフ</param>
		/// <param name="a_rOut">足す先</param>
		void AddParams(const LegacyGraph& a_graph, Animator& a_rOut)
		{
			// 旧形式はマップなので、名前順に並べて毎回同じ並びにする
			std::vector<const StateGraph::StateParameter*> _params;
			for (const auto& [_hash, _param] : a_graph.Parameters())
			{
				_params.push_back(&_param);
			}
			std::sort(_params.begin(), _params.end(), [](const auto* a_pLeft, const auto* a_pRight) { return a_pLeft->name < a_pRight->name; });

			for (const auto* _pParam : _params)
			{
				const UINT _hash = Core::String::ToHash(_pParam->name);
				if (const AnimatorParam* _pExisting = a_rOut.RefParam(_hash))
				{
					if (_pExisting->type != ConvertParamType(_pParam->type))
					{
						ENGINE_WARNING("[AnimatorConvert] パラメーター %s の型がアセットごとに違います(先の定義を使います)", _pParam->name.c_str());
					}
					continue;
				}

				AnimatorParam& _param = a_rOut.AddParam(_pParam->name, ConvertParamType(_pParam->type));
				_param.defaultFloat = _pParam->defaultFloat;
				_param.defaultInt = _pParam->defaultInt;
				_param.defaultBool = _pParam->defaultBool;
			}
		}

		/// <summary>
		/// 旧アセットのグラフを、レイヤーのグラフへ写す
		/// </summary>
		/// <param name="a_legacy">旧アセット</param>
		/// <param name="a_rGraph">写す先(空のグラフ)</param>
		/// <returns>すべて写せたら true。遷移先の無い矢印を捨てたら false</returns>
		bool ConvertGraph(const Resource::AnimatorAsset& a_legacy, AnimatorGraph& a_rGraph)
		{
			const LegacyGraph& _legacy = a_legacy.GetGraph();
			bool _isComplete = true;

			// ノード : エディターで作った順(nodeID)に並べる
			std::vector<const Resource::AnimatorNode*> _legacyNodes;
			for (const auto& [_hash, _node] : _legacy.Nodes())
			{
				_legacyNodes.push_back(&_node);
			}
			std::sort(_legacyNodes.begin(), _legacyNodes.end(), [](const auto* a_pLeft, const auto* a_pRight) { return a_pLeft->nodeID < a_pRight->nodeID; });

			// 旧の名前のハッシュ → 新しい GUID
			std::unordered_map<UINT, Core::GUID> _hashToGUID;
			for (const auto* _pLegacyNode : _legacyNodes)
			{
				AnimatorNode& _node = a_rGraph.AddNode(_pLegacyNode->name);
				if (_node.name != _pLegacyNode->name)
				{
					ENGINE_WARNING("[AnimatorConvert] %s : ノード名 %s が重なったので %s にしました", a_legacy.GetName().c_str(), _pLegacyNode->name.c_str(), _node.name.c_str());
					_isComplete = false;
				}

				_node.animID = _pLegacyNode->animID;
				_node.speed = _pLegacyNode->speed;
				_node.isLoop = _pLegacyNode->isLoop;
				_node.additiveWeight = _pLegacyNode->additiveWeight;
				_node.editorPos = _pLegacyNode->editorPos;

				_hashToGUID[_pLegacyNode->hash] = _node.guid;
			}

			// 開始ノード
			auto _startIt = _hashToGUID.find(_legacy.GetDefaultStartHash());
			if (_startIt != _hashToGUID.end())
			{
				a_rGraph.SetStartNode(_startIt->second);
			}

			// 矢印 : 遷移元ごとに、並び順(優先度)を保って写す
			for (const auto* _pLegacyNode : _legacyNodes)
			{
				auto _arrowsIt = _legacy.Arrows().find(_pLegacyNode->hash);
				if (_arrowsIt == _legacy.Arrows().end()) continue;

				const Core::GUID& _srcGUID = _hashToGUID[_pLegacyNode->hash];
				for (const auto& _legacyArrow : _arrowsIt->second)
				{
					auto _dstIt = _hashToGUID.find(_legacyArrow.dstStartHash);
					if (_dstIt == _hashToGUID.end())
					{
						ENGINE_WARNING("[AnimatorConvert] %s : ノード %s から遷移先の無い矢印を捨てました", a_legacy.GetName().c_str(), _pLegacyNode->name.c_str());
						_isComplete = false;
						continue;
					}

					TransitionArrow* _pArrow = a_rGraph.AddArrow(_srcGUID, _dstIt->second);
					if (!_pArrow) continue;

					_pArrow->blendDuration = _legacyArrow.blendDuration;
					for (const auto& _legacyCondition : _legacyArrow.conditions)
					{
						TransitionCondition _condition;
						_condition.paramHash = _legacyCondition.paramHash;
						_condition.op = ConvertCompareOp(_legacyCondition.op);
						_condition.thresholdFloat = _legacyCondition.thresholdFloat;
						_condition.thresholdInt = _legacyCondition.thresholdInt;
						_pArrow->conditions.push_back(_condition);
					}
				}
			}

			return _isComplete;
		}
	}

	bool Convert(const Resource::AnimatorAsset& a_base, const LegacyUpperLayer* a_pUpper, const Resource::Model* a_pModel, Animator& a_rOut)
	{
		bool _isComplete = true;

		a_rOut.Release();
		a_rOut.SetName(a_base.GetName());
		a_rOut.SetModelGUID(a_base.GetModelGUID());

		// パラメーター : 全レイヤーで共通なので、基本 → 上の順に合わせる
		AddParams(a_base.GetGraph(), a_rOut);
		if (a_pUpper && a_pUpper->pAsset)
		{
			AddParams(a_pUpper->pAsset->GetGraph(), a_rOut);
		}

		// レイヤー 0 : 基本(全身・上書き・重み 1)
		AnimatorLayer& _baseLayer = a_rOut.AddLayer("Base");
		_isComplete &= ConvertGraph(a_base, _baseLayer.RefGraph());

		// レイヤー 1 : 上に重ねていたもの
		if (a_pUpper && a_pUpper->pAsset)
		{
			AnimatorLayer& _upperLayer = a_rOut.AddLayer("Upper");
			_upperLayer.SetWeight(std::clamp(a_pUpper->weight, 0.0f, 1.0f));

			if (a_pUpper->boneMaskHash != 0)
			{
				const Resource::BoneMask* _pMask = a_pModel ? a_pModel->FindBoneMask(a_pUpper->boneMaskHash) : nullptr;
				if (_pMask)
				{
					_upperLayer.SetBoneMask(_pMask->name);
				}
				else
				{
					ENGINE_ERROR("[AnimatorConvert] %s : 上のレイヤーのボーンレイヤー(%u)の名前がモデルから引けません", a_base.GetName().c_str(), a_pUpper->boneMaskHash);
					_isComplete = false;
				}
			}

			_isComplete &= ConvertGraph(*a_pUpper->pAsset, _upperLayer.RefGraph());
		}

		// 条件 → パラメーターの番号を作り直す
		a_rOut.RebuildReferences();
		return _isComplete;
	}

	std::string ExportNextToLegacy(
		Resource::ResourceManager& a_rResourceManager,
		const Core::GUID& a_baseGUID,
		const Core::GUID& a_upperGUID,
		UINT a_upperBoneMaskHash,
		float a_upperWeight)
	{
		const auto _baseHandle = a_rResourceManager.LoadImmediate<Resource::AnimatorAsset>(a_baseGUID);
		const Resource::AnimatorAsset* _pBase = a_rResourceManager.Get(_baseHandle);
		if (!_pBase) return {};

		const Resource::AnimatorAsset* _pUpper = nullptr;
		if (a_upperGUID.IsValid())
		{
			const auto _upperHandle = a_rResourceManager.LoadImmediate<Resource::AnimatorAsset>(a_upperGUID);
			_pUpper = a_rResourceManager.Get(_upperHandle);
		}

		const auto _modelHandle = a_rResourceManager.LoadImmediate<Resource::Model>(_pBase->GetModelGUID());
		const Resource::Model* _pModel = a_rResourceManager.Get(_modelHandle);

		LegacyUpperLayer _upper;
		_upper.pAsset = _pUpper;
		_upper.boneMaskHash = a_upperBoneMaskHash;
		_upper.weight = a_upperWeight;

		Animator _animator;
		if (!Convert(*_pBase, _pUpper ? &_upper : nullptr, _pModel, _animator))
		{
			ENGINE_WARNING("[AnimatorConvert] %s の変換で写せなかったものがあります(ログを参照)", _pBase->GetName().c_str());
		}

		// 旧ファイルと同じフォルダ・同じ名前で、拡張子だけ新しい形式にする。
		// 変換したままのアニメーターはハンドルを持たないので、番号のまま書く
		const std::string _legacyPath = a_rResourceManager.RefAssetDatabase().GetFilePathFromGUID(a_baseGUID);
		if (_legacyPath.empty()) return {};

		const std::string _path = Core::File::GetDirFromPath(_legacyPath) + Core::File::GetFileNameWithoutExtension(_legacyPath);
		AnimatorIO::WriteRaw(_path, _animator);
		ENGINE_LOG("[AnimatorConvert] %s を書き出しました", _path.c_str());
		return _path;
	}
}
