#pragma once
#include "Engine/Graphics/D3D12/D3DObject/RootSignature/RootSignature.h"

namespace Engine::Graphics::D3D12
{
	/// <summary>ルートレンジ用中間構造体</summary>
	struct RootRangeInit
	{
		ERangeType type;				// レンジタイプ
		UINT shaderRegisterIndex;	// ルート定数などを使用する際のシェーダーインデックス
	};

	/// <summary>ルートパラメター用中間構造体</summary>
	struct RootParamInit
	{
		ERootParameterType paramType;				// パラメーター
		std::vector<RootRangeInit> rangeVec = {};	// レンジタイプ・インデックス
		UINT shaderRegisterIndex;					// ルート定数などを使用する際のシェーダーインデックス
	};

	/// <summary>ルートシグネチャ作成構造体</summary>
	struct RootSignatureDesc
	{
		RootSignatureDesc() {};

		void AddDescriptorHeap(std::vector<RootRangeInit> a_rangeVec)
		{
			RootParamInit _init = {};
			_init.paramType = ERootParameterType::DescriptorTable;
			_init.rangeVec = a_rangeVec;
			_init.shaderRegisterIndex = 0;
			paramVec.push_back(_init);
		}
		void AddRoot(ERootParameterType a_type, UINT a_shaderIndex)
		{
			RootParamInit _init = {};
			_init.paramType = a_type;
			_init.rangeVec = {};
			_init.shaderRegisterIndex = a_shaderIndex;
			paramVec.push_back(_init);
		}

		// ルートシグネチャフラグ
		D3D12_ROOT_SIGNATURE_FLAGS flags =
			D3D12_ROOT_SIGNATURE_FLAG_ALLOW_INPUT_ASSEMBLER_INPUT_LAYOUT |
			D3D12_ROOT_SIGNATURE_FLAG_DENY_HULL_SHADER_ROOT_ACCESS |
			D3D12_ROOT_SIGNATURE_FLAG_DENY_DOMAIN_SHADER_ROOT_ACCESS |
			D3D12_ROOT_SIGNATURE_FLAG_DENY_GEOMETRY_SHADER_ROOT_ACCESS;

		std::vector<RootParamInit> paramVec = {};	// ルートパラメーター構築情報

		bool isUseStaticSampler = true;				// スタティックサンプラーを使用するかどうか

		std::string name;
	};

	/// <summary>
	/// ビルダー
	/// 作る先のデバイスは呼び出し側(PipelineStateManager)が渡す
	/// </summary>
	class RootSignatureBuilder
	{
	public:

		static ComPtr<ID3D12RootSignature> CreateRootSignature(Graphics::D3D12::Device* a_pDevice, const D3D12_ROOT_SIGNATURE_DESC& a_desc);
		static ComPtr<ID3D12RootSignature> Create(Graphics::D3D12::Device* a_pDevice, const RootSignatureDesc& a_desc);
		static ComPtr<ID3D12RootSignature> Create(Graphics::D3D12::Device* a_pDevice, const std::string& a_path);
		static ComPtr<ID3D12RootSignature> Create(Graphics::D3D12::Device* a_pDevice, ComPtr<ID3DBlob> a_cpBlob);
	};
}