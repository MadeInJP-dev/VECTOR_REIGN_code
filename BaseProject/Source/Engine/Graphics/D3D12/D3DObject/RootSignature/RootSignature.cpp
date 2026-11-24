#include "Engine/Graphics/D3D12/D3DObject/RootSignature/RootSignature.h"

// CD3DX12_* のヘルパーはここだけで使う。
// プリコンパイル済みヘッダーへ置くと全翻訳単位に広がるため
#pragma warning(push, 0)
#include "d3dx12.h"
#pragma warning(pop)

#include "Engine/Graphics/D3D12/Builder/RootSignatureBuilder/RootSignatureBuilder.h"

namespace Engine::Graphics::D3D12
{
	namespace
	{
		// 種類ごとに次に振るレジスタ番号
		struct RegisterCounts
		{
			UINT cbv = 0;
			UINT srv = 0;
			UINT uav = 0;
			UINT sampler = 0;
		};

		// レンジ1つ(1個ぶん)。レジスタ番号は種類ごとの続き番号
		D3D12_DESCRIPTOR_RANGE MakeRange(ERangeType a_type, RegisterCounts& a_counts)
		{
			D3D12_DESCRIPTOR_RANGE _range = {};
			_range.NumDescriptors = 1;
			_range.OffsetInDescriptorsFromTableStart = D3D12_DESCRIPTOR_RANGE_OFFSET_APPEND;
			_range.RegisterSpace = 0;
			switch (a_type)
			{
			case ERangeType::CBV:		// 定数バッファビュー
				_range.RangeType = D3D12_DESCRIPTOR_RANGE_TYPE_CBV;
				_range.BaseShaderRegister = a_counts.cbv++;
				break;
			case ERangeType::SRV:		// シェーダーリソースビュー
				_range.RangeType = D3D12_DESCRIPTOR_RANGE_TYPE_SRV;
				_range.BaseShaderRegister = a_counts.srv++;
				break;
			case ERangeType::UAV:		// アンオーダーアクセスビュー
				_range.RangeType = D3D12_DESCRIPTOR_RANGE_TYPE_UAV;
				_range.BaseShaderRegister = a_counts.uav++;
				break;
			case ERangeType::Sampler:
				_range.RangeType = D3D12_DESCRIPTOR_RANGE_TYPE_SAMPLER;
				_range.BaseShaderRegister = a_counts.sampler++;
				break;
			default:
				break;
			}
			return _range;
		}

		// ルートパラメーター1つ。テーブルのレンジは a_outParam.second が持つ
		void BuildRootParameter(
			ERootParameterType a_type,
			const std::vector<ERangeType>& a_rangeTypes,
			RegisterCounts& a_counts,
			std::pair<D3D12_ROOT_PARAMETER, std::vector<D3D12_DESCRIPTOR_RANGE>>& a_outParam)
		{
			D3D12_ROOT_PARAMETER& _param = a_outParam.first;
			switch (a_type)
			{
			case ERootParameterType::RootCBV:
				_param = {};
				_param.ShaderVisibility = D3D12_SHADER_VISIBILITY_ALL;
				_param.ParameterType = D3D12_ROOT_PARAMETER_TYPE_CBV;
				_param.Descriptor.ShaderRegister = a_counts.cbv++;
				_param.Descriptor.RegisterSpace = 0;
				break;
			case ERootParameterType::RootSRV:
				_param = {};
				_param.ShaderVisibility = D3D12_SHADER_VISIBILITY_ALL;
				_param.ParameterType = D3D12_ROOT_PARAMETER_TYPE_SRV;
				_param.Descriptor.ShaderRegister = a_counts.srv++;
				_param.Descriptor.RegisterSpace = 0;
				break;
			case ERootParameterType::DescriptorTable:
			{
				a_outParam.second.clear();
				for (ERangeType _rangeType : a_rangeTypes)
				{
					a_outParam.second.push_back(MakeRange(_rangeType, a_counts));
				}
				_param.ShaderVisibility = D3D12_SHADER_VISIBILITY_ALL;
				_param.ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
				_param.DescriptorTable.pDescriptorRanges = a_outParam.second.data();
				_param.DescriptorTable.NumDescriptorRanges = static_cast<UINT>(a_outParam.second.size());
				break;
			}
			default:
				break;
			}
		}
	}

	RootSignature::RootSignature()
	{

	}
	bool RootSignature::Create(
		Graphics::D3D12::Device* a_pDevice,
		const std::vector<std::pair<ERootParameterType, std::vector<ERangeType>>>& a_rootParamsVec,
		bool a_isUseStaticSampler,
		const D3D12_ROOT_SIGNATURE_FLAGS* a_pFlags
	)
	{
		// アプリケーションの入力アセンブラ使用
		const D3D12_ROOT_SIGNATURE_FLAGS _flag = a_pFlags ? *a_pFlags :
			(D3D12_ROOT_SIGNATURE_FLAG_ALLOW_INPUT_ASSEMBLER_INPUT_LAYOUT |
			 D3D12_ROOT_SIGNATURE_FLAG_DENY_HULL_SHADER_ROOT_ACCESS |
			 D3D12_ROOT_SIGNATURE_FLAG_DENY_DOMAIN_SHADER_ROOT_ACCESS |
			 D3D12_ROOT_SIGNATURE_FLAG_DENY_GEOMETRY_SHADER_ROOT_ACCESS);

		// ルートパラメーター・レンジ作成。レジスタ番号は種類ごとに前から振る
		m_rootParameters.resize(a_rootParamsVec.size());
		RegisterCounts _counts = {};
		for (size_t _i = 0; _i < a_rootParamsVec.size(); ++_i)
		{
			BuildRootParameter(a_rootParamsVec[_i].first, a_rootParamsVec[_i].second, _counts, m_rootParameters[_i]);
		}

		for (auto& param : m_rootParameters)
		{
			// ルートパラメーター配列に追加
			m_rootParams.push_back(param.first);
		}

		// スタティックサンプラーの設定
		auto _sampler = CD3DX12_STATIC_SAMPLER_DESC(0, D3D12_FILTER_MIN_MAG_MIP_LINEAR);

		// ルートシグネチャの設定（設定したいルートパラメーターとスタティックサンプラーを入れる）
		D3D12_ROOT_SIGNATURE_DESC _desc = {};
		_desc.NumParameters = static_cast<UINT>(std::size(m_rootParams));	// ルートパラメーターの個数
		_desc.pParameters = m_rootParams.data();							// ルートパラメーターのポインタを入れる
		_desc.NumStaticSamplers = a_isUseStaticSampler ? 1u : 0u;			// サンプラーの個数を入れる
		_desc.pStaticSamplers = a_isUseStaticSampler ? &_sampler : nullptr;	// サンプラーのポインタを入れる
		_desc.Flags = _flag;												// フラグを設定

		// シリアライズして作る(失敗はあちらがログへ出す)
		m_pRootSignature = RootSignatureBuilder::CreateRootSignature(a_pDevice, _desc);
		return m_pRootSignature != nullptr;
	}

	bool RootSignature::Create(Graphics::D3D12::Device* a_pDevice, const std::vector<std::pair<ERootParameterType, std::vector<ERangeType>>>& a_rootParamsVec, D3D12_ROOT_SIGNATURE_FLAGS a_flags, bool a_isUseStaticSampler)
	{
		D3D12_ROOT_SIGNATURE_FLAGS _flags;
		_flags = a_flags;

		return Create(
			a_pDevice,
			a_rootParamsVec,
			a_isUseStaticSampler,
			&_flags
		);
	}
	
	bool RootSignature::IsValid()
	{
		return m_isValid;
	}

	ID3D12RootSignature* RootSignature::Get() const
	{
		return m_pRootSignature.Get();
	}
}