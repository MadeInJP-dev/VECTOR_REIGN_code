#include "Engine/Graphics/RenderingPipeline/RenderGraph/RenderGraph.h"

#include "Engine/Graphics/RenderingPipeline/Core/Pass/Pass.h"

//==========================================================================================
// RenderGraph の検証 : 繋ぎ方だけで分かる不備を拾う(GPU には触らない)
//==========================================================================================
namespace Engine::Graphics::Pipeline
{
	namespace
	{
		// 入力スロットを1つに決める鍵(パスの GUID とスロットの番号)
		uint64_t MakeInputKey(const Core::GUID& a_guid, uint32_t a_slotID)
		{
			return (static_cast<uint64_t>(std::hash<Core::GUID>{}(a_guid)) << 32) ^ a_slotID;
		}
	}

	bool RenderGraph::IsWriteAccess(EAccessType a_accessType)
	{
		switch (a_accessType)
		{
		case EAccessType::RTV:
		case EAccessType::UAV:
		case EAccessType::DepthWrite:
		case EAccessType::CopyDst:
			return true;
		default:
			return false;
		}
	}

	bool RenderGraph::IsReadAccess(EAccessType a_accessType)
	{
		switch (a_accessType)
		{
		case EAccessType::SRV:
		case EAccessType::UAV:
		case EAccessType::DepthRead:
		case EAccessType::CopySrc:
			return true;
		default:
			return false;
		}
	}

	// 繋いでよい組み合わせか。
	// UAV は読み書きの両方に出てくるので、write / read の判定は重なる
	bool RenderGraph::IsConnectable(const Slot& a_srcSlot, const Slot& a_dstSlot, std::string* a_pOutReason)
	{
		auto _fail = [a_pOutReason](const char* a_reason)
			{
				if (a_pOutReason) *a_pOutReason = a_reason;
				return false;
			};

		// 向き : 出力スロットから入力スロットへしか繋がない
		if (a_srcSlot.isIn)  return _fail("接続元が入力スロットです");
		if (!a_dstSlot.isIn) return _fail("接続先が出力スロットです");

		// リソースタイプ : テクスチャにバッファは繋げない
		if (a_srcSlot.type != a_dstSlot.type) return _fail("リソースタイプが違います(Texture/Buffer)");

		// アクセスタイプ : 作る側が書き込みになっていること
		if (!IsWriteAccess(a_srcSlot.accessType)) return _fail("接続元が書き込みアクセスではありません");

		// 「すでに描かれている絵へ描き足す」つなぎ。
		// 受け側も書き込みアクセスなら、消して描き直すのではなく重ねる意味になる。
		// スカイ・パーティクル・UI のように、前段の結果へ上描きするパスがこれで前段の後ろに並ぶ。
		//
		// 書き方(RTV/UAV/深度)が揃っている必要は無い。
		// コンピュートが描いた絵へラスタで描き足す組み合わせは普通にある
		// (スカイ(UAV) -> パーティクル(RTV) / 魚眼(UAV) -> デバッグ線(RTV))。
		// ステートはグラフが受け側のアクセスへ遷移させるので、ここで揃える必要は無い
		if (IsWriteAccess(a_dstSlot.accessType)) return true;

		if (!IsReadAccess(a_dstSlot.accessType))  return _fail("接続先が読み取りアクセスではありません");

		return true;
	}

	// 繋ぎ方だけで分かる不備をまとめて拾う。
	// GPUには触らないので、エディターから呼んで結果を出してもよい
	// 繋ぎ方だけで分かる不備をまとめて拾う。
	// GPUには触らないので、エディターから呼んで結果を出してもよい
	bool RenderGraph::Validate(std::vector<ValidationIssue>* a_pOutIssueVec) const
	{
		m_validationIssueVec.clear();

		// パスをGUIDで引けるようにしておく(接続の検証で何度も引くため)
		std::unordered_map<Core::GUID, const Pass*> _passMap = {};
		for (const auto& _upPass : m_passes)
		{
			if (!_upPass) continue;
			_passMap.emplace(_upPass->GetGUID(), _upPass.get());
		}

		// 入力スロットが何本の線を受けているか。1本を超えたら繋ぎ方がおかしい
		InputLinkCountMap _inputLinkCountMap = {};
		ValidateConnections(_passMap, _inputLinkCountMap);
		ValidateInputLinks(_inputLinkCountMap);
		ValidateCycles(_passMap);

		//----------------------------------------------------------------------------------
		// 結果
		//----------------------------------------------------------------------------------
		bool _isValid = true;
		for (const ValidationIssue& _issue : m_validationIssueVec)
		{
			if (_issue.level == ValidationIssue::ELevel::Error) _isValid = false;
		}

		if (a_pOutIssueVec) *a_pOutIssueVec = m_validationIssueVec;
		return _isValid;
	}

	void RenderGraph::PushIssue(ValidationIssue::ELevel a_level, const Core::GUID& a_guid, std::string a_message) const
	{
		ValidationIssue _issue = {};
		_issue.level = a_level;
		_issue.passGUID = a_guid;
		_issue.message = std::move(a_message);
		m_validationIssueVec.push_back(std::move(_issue));
	}

	// 接続の検証 : 線の両端のパスとスロットがあり、繋いでよい組み合わせか
	void RenderGraph::ValidateConnections(const PassMap& a_passMap, InputLinkCountMap& a_outInputLinkCountMap) const
	{
		for (const auto& [_srcGUID, _connectionVec] : m_connectionMap)
		{
			auto _srcIt = a_passMap.find(_srcGUID);
			if (_srcIt == a_passMap.end())
			{
				PushIssue(ValidationIssue::ELevel::Error, _srcGUID, "接続元のパスがありません");
				continue;
			}
			const Pass* _pSrc = _srcIt->second;

			for (const Connection& _connection : _connectionVec)
			{
				auto _dstIt = a_passMap.find(_connection.dstPassGUID);
				if (_dstIt == a_passMap.end())
				{
					PushIssue(ValidationIssue::ELevel::Error, _srcGUID,
						_pSrc->GetName() + " : 接続先のパスがありません");
					continue;
				}
				const Pass* _pDst = _dstIt->second;

				const Slot* _pSrcSlot = _pSrc->FindOutputSlot(_connection.srcSlotID);
				if (!_pSrcSlot)
				{
					PushIssue(ValidationIssue::ELevel::Error, _srcGUID,
						_pSrc->GetName() + " : 接続元の出力スロットがありません");
					continue;
				}

				const Slot* _pDstSlot = _pDst->FindInputSlot(_connection.dstSlotID);
				if (!_pDstSlot)
				{
					PushIssue(ValidationIssue::ELevel::Error, _connection.dstPassGUID,
						_pDst->GetName() + " : 接続先の入力スロットがありません");
					continue;
				}

				std::string _reason = {};
				if (!IsConnectable(*_pSrcSlot, *_pDstSlot, &_reason))
				{
					PushIssue(ValidationIssue::ELevel::Error, _connection.dstPassGUID,
						_pSrc->GetName() + "." + _pSrcSlot->pinName + " -> " +
						_pDst->GetName() + "." + _pDstSlot->pinName + " : " + _reason);
					continue;
				}

				a_outInputLinkCountMap[MakeInputKey(_connection.dstPassGUID, _connection.dstSlotID)]++;
			}
		}
	}

	// 必須入力の未接続と、1つの入力に線が複数入っていないか
	void RenderGraph::ValidateInputLinks(InputLinkCountMap& a_inputLinkCountMap) const
	{
		for (const auto& _upPass : m_passes)
		{
			if (!_upPass) continue;

			for (const Slot& _in : _upPass->GetInputSlots())
			{
				const int _linkCount = a_inputLinkCountMap[MakeInputKey(_upPass->GetGUID(), _in.slotID)];

				if (_linkCount > 1)
				{
					PushIssue(ValidationIssue::ELevel::Error, _upPass->GetGUID(),
						_upPass->GetName() + "." + _in.pinName + " : 入力に線が複数入っています");
				}

				if (_linkCount != 0) continue;

				if (_in.isRequired)
				{
					PushIssue(ValidationIssue::ELevel::Error, _upPass->GetGUID(),
						_upPass->GetName() + "." + _in.pinName + " : 必須の入力が繋がっていません");
				}
				else
				{
					PushIssue(ValidationIssue::ELevel::Warning, _upPass->GetGUID(),
						_upPass->GetName() + "." + _in.pinName + " : 入力が繋がっていません(任意)");
				}
			}
		}
	}

	//======================================================================================
	// 循環依存
	//
	// 実行順を決めるのと同じ辺の張り方で数えて、全部を消化できるかだけを見る。
	// ここで拾っておくと、Compile() のソートが落ちる前に理由を出せる
	//======================================================================================
	void RenderGraph::ValidateCycles(const PassMap& a_passMap) const
	{
		std::vector<const Pass*> _nodeVec = {};
		_nodeVec.reserve(m_passes.size());
		for (const auto& _upPass : m_passes)
		{
			if (_upPass) _nodeVec.push_back(_upPass.get());
		}

		const size_t _nodeCount = _nodeVec.size();
		std::vector<std::vector<size_t>> _edgeVec(_nodeCount);
		std::vector<size_t> _indegreeVec(_nodeCount, 0);

		// 接続をたどって「dst は src に依存する」を辺にする
		for (const auto& [_srcGUID, _connectionVec] : m_connectionMap)
		{
			for (const Connection& _connection : _connectionVec)
			{
				// Temporal の接続は前フレームを読むだけなので、循環の輪には数えない
				{
					auto _dstIt = a_passMap.find(_connection.dstPassGUID);
					if (_dstIt != a_passMap.end())
					{
						const Slot* _pDstSlot = _dstIt->second->FindInputSlot(_connection.dstSlotID);
						if (_pDstSlot && _pDstSlot->isTemporal) continue;
					}
				}

				size_t _srcIndex = _nodeCount;
				size_t _dstIndex = _nodeCount;
				for (size_t _i = 0; _i < _nodeCount; ++_i)
				{
					if (_nodeVec[_i]->GetGUID() == _srcGUID) _srcIndex = _i;
					if (_nodeVec[_i]->GetGUID() == _connection.dstPassGUID) _dstIndex = _i;
				}
				if (_srcIndex >= _nodeCount || _dstIndex >= _nodeCount) continue;
				if (_srcIndex == _dstIndex) continue;

				_edgeVec[_srcIndex].push_back(_dstIndex);
				_indegreeVec[_dstIndex]++;
			}
		}

		std::queue<size_t> _queue = {};
		for (size_t _i = 0; _i < _nodeCount; ++_i)
		{
			if (_indegreeVec[_i] == 0) _queue.push(_i);
		}

		size_t _sortedCount = 0;
		while (!_queue.empty())
		{
			size_t _index = _queue.front();
			_queue.pop();
			++_sortedCount;

			for (size_t _next : _edgeVec[_index])
			{
				if (--_indegreeVec[_next] == 0) _queue.push(_next);
			}
		}

		// 消化しきれなかったノードが輪の中に居る
		if (_sortedCount != _nodeCount)
		{
			for (size_t _i = 0; _i < _nodeCount; ++_i)
			{
				if (_indegreeVec[_i] == 0) continue;
				PushIssue(ValidationIssue::ELevel::Error, _nodeVec[_i]->GetGUID(),
					_nodeVec[_i]->GetName() + " : 循環依存の中にあります");
			}
		}
	}
}
