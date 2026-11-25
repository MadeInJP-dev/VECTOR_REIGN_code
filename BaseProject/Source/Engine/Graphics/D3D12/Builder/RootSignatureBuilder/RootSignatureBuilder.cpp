#include "Engine/Graphics/D3D12/Builder/RootSignatureBuilder/RootSignatureBuilder.h"

// CD3DX12_* のヘルパーと D3DReadFileToBlob はここだけで使う。
// プリコンパイル済みヘッダーへ置くと全翻訳単位に広がるため
#pragma warning(push, 0)
#include "d3dx12.h"
#include <d3dcompiler.h>
#pragma warning(pop)
namespace Engine::Graphics::D3D12
{
	namespace
	{
		// シリアライズ済みのバイナリからルートシグネチャを作る
		ComPtr<ID3D12RootSignature> CreateFromBlob(Graphics::D3D12::Device* a_pDevice, ID3DBlob* a_pBlob)
		{
			ComPtr<ID3D12RootSignature> _pRootSignature = nullptr;
			const auto _hr = a_pDevice->CreateRootSignature(
				0,												// GPUが複数ある場合のノード（基本一個想定でいいから0）
				a_pBlob->GetBufferPointer(),					// シリアライズしたデータのポインタ
				a_pBlob->GetBufferSize(),						// シリアライズしたデータのサイズ
				IID_PPV_ARGS(_pRootSignature.GetAddressOf())	// ルートシグネチャ格納先ポインタ
			);
			if (FAILED(_hr))
			{
				ENGINE_ERRLOG(false, "ルートシグネチャの生成に失敗");
				return nullptr;
			}

			return _pRootSignature;
		}

		D3D12_DESCRIPTOR_RANGE_TYPE ToRangeType(ERangeType a_type)
		{
			switch (a_type)
			{
			case ERangeType::CBV:		return D3D12_DESCRIPTOR_RANGE_TYPE_CBV;		// 定数バッファビュー
			case ERangeType::SRV:		return D3D12_DESCRIPTOR_RANGE_TYPE_SRV;		// シェーダーリソースビュー
			case ERangeType::UAV:		return D3D12_DESCRIPTOR_RANGE_TYPE_UAV;		// アンオーダーアクセスビュー
			case ERangeType::Sampler:	return D3D12_DESCRIPTOR_RANGE_TYPE_SAMPLER;	// サンプラー
			}
			return D3D12_DESCRIPTOR_RANGE_TYPE_SRV;
		}

		// ディスクリプタテーブルのレンジを作る。1 レンジ 1 個で、前のレンジの続きに並べる
		void BuildRanges(const RootParamInit& a_paramInit, std::vector<D3D12_DESCRIPTOR_RANGE>& a_outRanges)
		{
			a_outRanges.resize(a_paramInit.rangeVec.size());
			for (size_t _j = 0; _j < a_paramInit.rangeVec.size(); ++_j)
			{
				const auto& _rangeInit = a_paramInit.rangeVec[_j];
				a_outRanges[_j] = {};
				a_outRanges[_j].NumDescriptors = 1;
				a_outRanges[_j].OffsetInDescriptorsFromTableStart = D3D12_DESCRIPTOR_RANGE_OFFSET_APPEND;
				a_outRanges[_j].RegisterSpace = 0;
				a_outRanges[_j].BaseShaderRegister = _rangeInit.shaderRegisterIndex;
				a_outRanges[_j].RangeType = ToRangeType(_rangeInit.type);
			}
		}

		// ルートパラメーターを 1 つ作る。テーブルのレンジは a_outRanges が持つ
		D3D12_ROOT_PARAMETER BuildRootParameter(const RootParamInit& a_paramInit, std::vector<D3D12_DESCRIPTOR_RANGE>& a_outRanges)
		{
			D3D12_ROOT_PARAMETER _param = {};
			_param.ShaderVisibility = D3D12_SHADER_VISIBILITY_ALL;

			switch (a_paramInit.paramType)
			{
			case ERootParameterType::RootCBV:			// ルート定数
				_param.ParameterType = D3D12_ROOT_PARAMETER_TYPE_CBV;
				_param.Descriptor.ShaderRegister = a_paramInit.shaderRegisterIndex;
				_param.Descriptor.RegisterSpace = 0;
				break;
			case ERootParameterType::RootSRV:			// ルートSRV
				_param.ParameterType = D3D12_ROOT_PARAMETER_TYPE_SRV;
				_param.Descriptor.ShaderRegister = a_paramInit.shaderRegisterIndex;
				_param.Descriptor.RegisterSpace = 0;
				break;
			case ERootParameterType::DescriptorTable:	// ディスクリプタテーブル
				BuildRanges(a_paramInit, a_outRanges);
				_param.ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
				_param.DescriptorTable.pDescriptorRanges = a_outRanges.data();
				_param.DescriptorTable.NumDescriptorRanges = static_cast<UINT>(a_outRanges.size());
				break;
			default:
				break;
			}
			return _param;
		}
	}

	ComPtr<ID3D12RootSignature> RootSignatureBuilder::CreateRootSignature(Graphics::D3D12::Device* a_pDevice, const D3D12_ROOT_SIGNATURE_DESC& a_desc)
	{
		ComPtr<ID3DBlob> _pBlob = nullptr;		// シリアライズ済みルートシグネチャ(GPUに渡す最終バイナリ)
		ComPtr<ID3DBlob> _pErrorBlob = nullptr;	// シリアライズに失敗したときのエラーメッセージが入るバッファ

		const auto _hr = D3D12SerializeRootSignature(
			&a_desc,
			D3D_ROOT_SIGNATURE_VERSION_1_0,
			_pBlob.GetAddressOf(),
			_pErrorBlob.GetAddressOf()
		);
		if (FAILED(_hr))
		{
			ENGINE_ERRLOG(false, "ルートシグネチャシリアライズに失敗");
			return nullptr;
		}

		return CreateFromBlob(a_pDevice, _pBlob.Get());
	}

	ComPtr<ID3D12RootSignature> RootSignatureBuilder::Create(Graphics::D3D12::Device* a_pDevice, const RootSignatureDesc& a_desc)
	{
		const size_t _paramCount = a_desc.paramVec.size();
		std::vector<D3D12_ROOT_PARAMETER> _rootParams(_paramCount);
		std::vector<std::vector<D3D12_DESCRIPTOR_RANGE>> _rangeStorage(_paramCount);	// テーブルのレンジ(作り終えるまで持つ)

		for (size_t _i = 0; _i < _paramCount; ++_i)
		{
			_rootParams[_i] = BuildRootParameter(a_desc.paramVec[_i], _rangeStorage[_i]);
		}

		// スタティックサンプラーの設定
		auto _sampler = CD3DX12_STATIC_SAMPLER_DESC(0, D3D12_FILTER_MIN_MAG_MIP_LINEAR);

		// ルートシグネチャの設定（設定したいルートパラメーターとスタティックサンプラーを入れる）
		D3D12_ROOT_SIGNATURE_DESC _desc = {};
		_desc.NumParameters = static_cast<UINT>(_rootParams.size());
		_desc.pParameters = _rootParams.empty() ? nullptr : _rootParams.data();
		_desc.Flags = a_desc.flags;
		_desc.NumStaticSamplers = a_desc.isUseStaticSampler ? 1 : 0;
		_desc.pStaticSamplers = a_desc.isUseStaticSampler ? &_sampler : nullptr;

		return CreateRootSignature(a_pDevice, _desc);
	}

	ComPtr<ID3D12RootSignature> RootSignatureBuilder::Create(Graphics::D3D12::Device* a_pDevice, const std::string& a_path)
	{
		// シェーダーバイトコードに埋め込んだルートシグネチャを読む
		ComPtr<ID3DBlob> _pBlob = nullptr;
		const auto _hr = D3DReadFileToBlob(
			Core::String::ToWideString(a_path).c_str(),
			_pBlob.ReleaseAndGetAddressOf()
		);
		if (FAILED(_hr))
		{
			ENGINE_ERRLOG(false, "ルートシグネチャ生成用のシェーダーファイル読み込みに失敗");
			return nullptr;
		}

		return CreateFromBlob(a_pDevice, _pBlob.Get());
	}

	ComPtr<ID3D12RootSignature> RootSignatureBuilder::Create(Graphics::D3D12::Device* a_pDevice, ComPtr<ID3DBlob> a_cpBlob)
	{
		return CreateFromBlob(a_pDevice, a_cpBlob.Get());
	}
}
