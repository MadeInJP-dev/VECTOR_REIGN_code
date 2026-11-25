#include "Engine/Graphics/RenderingPipeline/RenderGraph/RenderGraph.h"

#include "Engine/Graphics/RenderingPipeline/Core/Pass/Pass.h"
#include "Engine/Graphics/RenderingPipeline/RenderGraph/Resource/ResourceRegistry.h"
#include "Engine/Graphics/Frame/RenderContext/RenderContext.h"
#include "Engine/Graphics/D3D12/DescriptorHeapManager/DescriptorHeapManager.h"

//==========================================================================================
// RenderGraph の焼き込み : 実体の割り当てが済んだ後に、出力先・ビューの番号・バリアの実体を
// パスごとの実行データへ埋める。実行時に文字列やスロットを引き直さないため
//==========================================================================================
namespace Engine::Graphics::Pipeline
{
	// 宣言から焼き込んだものを張る。
	// 実行時に文字列やスロットを引き直すことはもう無い
	void RenderGraph::ApplyStaticBindings(RenderContext* a_pRenderContext, const CompiledPass& a_compiledPass, uint32_t a_parity)
	{
		Pass* _pPass = a_compiledPass.pPass;
		if (!_pPass || !a_pRenderContext) return;

		const bool _isCompute = (_pPass->GetPipelineType() == EPassPipelineType::Compute);

		// ヒープ : シェーダー可視のヒープとサンプラーヒープを張るだけ(コピーはしない)
		if (_pPass->GetHeapMode() == EPassHeapMode::Bindless)
		{
			a_pRenderContext->BindBindlessHeaps();
		}

		// ルートシグネチャ : ハンドルから実体を引くのは使う直前
		if (_pPass->GetRootSignature().IsValid())
		{
			if (_isCompute)	a_pRenderContext->SetComputeRootSignature(_pPass->GetRootSignature());
			else			a_pRenderContext->SetGraphicsRootSignature(_pPass->GetRootSignature());
		}

		// パイプラインステート
		if (_pPass->GetPSOHandle().IsValid())
		{
			if (_isCompute)	a_pRenderContext->SetComputePSO(_pPass->GetPSOHandle());
			else			a_pRenderContext->SetGraphicPSO(_pPass->GetPSOHandle());
		}

		// ルートシグネチャが無いとルート定数は張れない
		if (a_compiledPass.binds.empty()) return;
		if (!_pPass->GetRootSignature().IsValid()) return;

		//------------------------------------------------------------------------------
		// ビューの番号をルート定数で渡す。
		// ルートパラメータの位置はスロットが宣言した番号のまま
		// (シェーダー側は同じ位置に RootConstants を置き、cbuffer の uint で受けて
		//  ResourceDescriptorHeap[番号] で引く)
		//------------------------------------------------------------------------------
		const auto& _indices = a_compiledPass.descriptorIndex[a_parity];
		for (const PassBind& _bind : a_compiledPass.binds)
		{
			if (static_cast<size_t>(_bind.firstIndex) + _bind.count > _indices.size()) continue;

			std::span<const UINT> _span(_indices.data() + _bind.firstIndex, _bind.count);
			if (_isCompute)	a_pRenderContext->ComputeBindDescriptorIndices(_bind.rootIndex, _span);
			else			a_pRenderContext->GraphicsBindDescriptorIndices(_bind.rootIndex, _span);
		}
	}

	// 各パスの出力先を焼き込む。
	// 実行時にスロットから引き直すと毎フレーム同じ探索を繰り返すことになる
	// 各パスの出力先を焼き込む。
	// 実行時にスロットから引き直すと毎フレーム同じ探索を繰り返すことになる
	void RenderGraph::ResolveDescriptors()
	{
		if (!m_pHeapManager) return;

		for (CompiledPass& _compiledPass : m_compilePasses)
		{
			_compiledPass.rtvHandles[0].clear();
			_compiledPass.rtvHandles[1].clear();
			_compiledPass.clearRtvIndices.clear();
			_compiledPass.clearRtvColors.clear();
			_compiledPass.dsvHandle[0] = { 0 };
			_compiledPass.dsvHandle[1] = { 0 };
			_compiledPass.hasDSV = false;
			_compiledPass.isDepthClear = false;

			Pass* _pPass = _compiledPass.pPass;
			if (!_pPass) continue;

			// PSOを焼くのに要る出力フォーマット。偶奇で変わらないので片方だけ集める
			std::vector<DXGI_FORMAT> _rtvFormatVec = {};
			DXGI_FORMAT _dsvFormat = DXGI_FORMAT_UNKNOWN;

			ResolveRenderTargets(_compiledPass, _rtvFormatVec, _dsvFormat);

			// 出力フォーマットが決まったので、このパスのPSOを組めるようにする。
			//
			// 鍵にするのはパスが名乗る名前。
			// 名乗らないパス(モデルを受け取らないパス)は表示名で構わない
			const char* _pShadingName = _pPass->GetShadingPassName();
			const std::string& _psoKeyName = _pShadingName ? std::string(_pShadingName) : _pPass->GetName();

			_pPass->RefPipelineBuilder().Init(_rtvFormatVec, _dsvFormat, _psoKeyName);

			ResolveDescriptorIndices(_compiledPass);
		}
	}

	// スロットとフレームの偶奇から実体を引く。
	// Temporal でなければ偶奇に関わらず同じものになる
	D3D12::GPUResource* RenderGraph::RefSlotResource(const Slot& a_slot, uint32_t a_parity) const
	{
		const VirtualResource* _pVirtual = GetVirtualResource(a_slot.resourceID);
		if (!_pVirtual) return nullptr;

		const uint32_t _slice = VirtualResource::ToSlice(a_slot, _pVirtual->IsTemporal());
		const uint32_t _index = _pVirtual->IsTemporal() ? ((a_parity + _slice) & 1u) : 0u;

		return RefGPUResource(a_slot.resourceID, _index);
	}

	// 出力先(RTV / DSV)とクリア指定を、偶数フレーム用と奇数フレーム用の両方焼き込む。
	// PSO を焼くのに要る出力フォーマットも集める
	void RenderGraph::ResolveRenderTargets(CompiledPass& a_compiledPass, std::vector<DXGI_FORMAT>& a_outRtvFormatVec, DXGI_FORMAT& a_outDsvFormat)
	{
		for (uint32_t _parity = 0; _parity < 2; ++_parity)
		{
			// この偶奇で書き込みDSVを決めたか。
			// 偶奇をまたいで持ち越すと、片方の焼き込みが丸ごと抜ける
			bool _isDepthWriteBound = false;

			// ---- 出力側 : RTV / DSV ----
			for (const Slot& _out : a_compiledPass.pPass->GetOutputSlots())
			{
				if (_parity == 0)
				{
					const VirtualResource* _pVirtual = GetVirtualResource(_out.resourceID);
					const DXGI_FORMAT _format = _pVirtual ? _pVirtual->GetFormat() : DXGI_FORMAT_UNKNOWN;

					if (_out.accessType == EAccessType::RTV)				a_outRtvFormatVec.push_back(_format);
					else if (_out.accessType == EAccessType::DepthWrite)	a_outDsvFormat = _format;
				}

				D3D12::GPUResource* _pResource = RefSlotResource(_out, _parity);
				if (!_pResource) continue;

				if (_out.accessType == EAccessType::RTV)
				{
					a_compiledPass.rtvHandles[_parity].push_back(m_pHeapManager->GetCPU(_pResource->GetRTV()));

					// クリア対象の並びは偶奇で変わらないので、片方だけ数える
					if (_parity == 0 && _out.loadOp == ELoadOp::Clear)
					{
						a_compiledPass.clearRtvIndices.push_back(a_compiledPass.rtvHandles[0].size() - 1);

						// 色は仮想リソース側から引く。
						// 生成時のクリアバリューもここから作っているので、
						// 同じものを渡さないとドライバの最適化が効かず警告も出る
						const VirtualResource* _pClearTarget = GetVirtualResource(_out.resourceID);
						a_compiledPass.clearRtvColors.push_back(
							_pClearTarget ? _pClearTarget->GetClearColor() : _out.clearColor);
					}
				}
				else if (_out.accessType == EAccessType::DepthWrite)
				{
					a_compiledPass.dsvHandle[_parity] = m_pHeapManager->GetCPU(_pResource->GetDSV());
					a_compiledPass.hasDSV = true;
					_isDepthWriteBound = true;

					if (_out.loadOp == ELoadOp::Clear) a_compiledPass.isDepthClear = true;
				}
			}

			// ---- 入力側 : 深度を読むだけのパスは読み取り専用DSVを張る ----
			//
			// 出力側で書き込みDSVを決めていたらそちらを優先する。
			// ここで見るのは「この偶奇で決めたか」であって hasDSV ではない。
			// hasDSV は偶奇をまたいで立ちっぱなしになるので、それで打ち切ると
			// 偶数フレームぶんだけ焼いて奇数フレームぶんが 0 のまま残り、
			// 深度を読むだけのパス(パーティクル・デバッグ線)が
			// 空のDSVで OMSetRenderTargets を叩いて落ちる
			if (_isDepthWriteBound) continue;

			for (const Slot& _in : a_compiledPass.pPass->GetInputSlots())
			{
				if (_in.accessType != EAccessType::DepthRead) continue;

				// 深度を読むだけのパスも、モデルを描くなら PSO に深度のフォーマットが要る
				// (半透明パス : 深度テストだけして書かない)。
				// 入れないと PSO は深度なしで焼かれ、張った DSV と食い違って描画が落とされる
				if (_parity == 0 && a_outDsvFormat == DXGI_FORMAT_UNKNOWN)
				{
					const VirtualResource* _pVirtual = GetVirtualResource(_in.resourceID);
					if (_pVirtual) a_outDsvFormat = _pVirtual->GetFormat();
				}

				D3D12::GPUResource* _pResource = RefSlotResource(_in, _parity);
				if (!_pResource) continue;

				a_compiledPass.dsvHandle[_parity] = m_pHeapManager->GetCPU(_pResource->GetReadOnlyDSV());
				a_compiledPass.hasDSV = true;
				break;
			}
		}
	}

	//======================================================================================
	// SRV / UAV の番号
	//
	// ルートパラメータ番号を指定したスロットだけを、番号ごとにまとめて並べる。
	// 入力を先に見るのは、宣言順がそのままルート定数の並びになるため
	//======================================================================================
	void RenderGraph::ResolveDescriptorIndices(CompiledPass& a_compiledPass)
	{
		a_compiledPass.descriptorIndex[0].clear();
		a_compiledPass.descriptorIndex[1].clear();
		a_compiledPass.binds.clear();

		// 同じ番号のスロットを集める(番号の小さい順に張る)
		std::map<int, std::vector<const Slot*>> _rootSlotMap = {};
		for (const Slot& _in : a_compiledPass.pPass->GetInputSlots())
		{
			if (_in.rootParamIndex < 0) continue;
			_rootSlotMap[_in.rootParamIndex].push_back(&_in);
		}
		for (const Slot& _out : a_compiledPass.pPass->GetOutputSlots())
		{
			if (_out.rootParamIndex < 0) continue;
			_rootSlotMap[_out.rootParamIndex].push_back(&_out);
		}

		for (const auto& [_rootIndex, _slotVec] : _rootSlotMap)
		{
			PassBind _bind = {};
			_bind.rootIndex = static_cast<UINT>(_rootIndex);
			_bind.firstIndex = static_cast<uint16_t>(a_compiledPass.descriptorIndex[0].size());
			_bind.count = static_cast<uint16_t>(_slotVec.size());

			for (uint32_t _parity = 0; _parity < 2; ++_parity)
			{
				for (const Slot* _pSlot : _slotVec)
				{
					D3D12::GPUResource* _pResource = RefSlotResource(*_pSlot, _parity);
					if (!_pResource)
					{
						a_compiledPass.descriptorIndex[_parity].push_back(CompiledPass::INVALID_DESCRIPTOR_INDEX);
						continue;
					}

					switch (_pSlot->accessType)
					{
					case EAccessType::UAV:
						a_compiledPass.descriptorIndex[_parity].push_back(_pResource->GetUAV().GetIndex());
						break;

					// 深度を読むときも、シェーダーからは SRV として引く
					case EAccessType::SRV:
					case EAccessType::DepthRead:
					default:
						a_compiledPass.descriptorIndex[_parity].push_back(_pResource->GetSRV().GetIndex());
						break;
					}
				}
			}

			a_compiledPass.binds.push_back(_bind);
		}
	}

	//======================================================================================
	//
	// バリア構築
	//
	//======================================================================================

	// 積んであるバリアへ物理リソースのポインタを埋める。
	// バリアを積む時点(Compile)ではまだ実体が無いので、割り当てが済んでから解決する
	void RenderGraph::ResolveBarrierResources()
	{
		auto _resolve = [this](std::vector<ResourceBarrier>& a_barrierVec)
			{
				for (ResourceBarrier& _barrier : a_barrierVec)
				{
					const VirtualResource* _pVirtual = GetVirtualResource(_barrier.resourceID);
					if (!_pVirtual)
					{
						_barrier.pResource[0] = nullptr;
						_barrier.pResource[1] = nullptr;
						continue;
					}

					// Temporal はフレームの偶奇で触る物理が入れ替わるので両方を焼き込む。
					// そうでなければどちらも同じ実体になる
					for (uint32_t _parity = 0; _parity < 2; ++_parity)
					{
						const uint32_t _index = _pVirtual->IsTemporal()
							? ((_parity + _barrier.slice) & 1u)
							: 0u;

						_barrier.pResource[_parity] = RefGPUResource(_barrier.resourceID, _index);
					}
				}
			};

		for (CompiledPass& _compiledPass : m_compilePasses)
		{
			_resolve(_compiledPass.preBarriers);
		}
		_resolve(m_endBarriers);

		//----------------------------------------------------------------------------------
		// エイリアシングバリア
		//
		// 使い回しの対象からは履歴つき(Temporal)を外してあるので、
		// フレームの偶奇で実体が入れ替わることはない。両方に同じものを入れる。
		//
		// before は席の一人目だと空の識別子で、引くと nullptr になる。
		// D3D12 ではこれが「このヒープのどれかが前の使い手」の意味になるので、
		// 引けなかったこと自体は異常ではない
		//----------------------------------------------------------------------------------
		for (CompiledPass& _compiledPass : m_compilePasses)
		{
			for (AliasingBarrier& _barrier : _compiledPass.preAliasingBarriers)
			{
				D3D12::GPUResource* _pBefore = RefGPUResource(_barrier.before, 0);
				D3D12::GPUResource* _pAfter = RefGPUResource(_barrier.after, 0);

				_barrier.pBeforeResource[0] = _pBefore;
				_barrier.pBeforeResource[1] = _pBefore;
				_barrier.pAfterResource[0] = _pAfter;
				_barrier.pAfterResource[1] = _pAfter;
			}
		}
	}
}
