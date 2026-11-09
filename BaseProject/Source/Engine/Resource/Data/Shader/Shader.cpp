#include "Shader.h"

#include "Engine/Resource/Data/Shader/IO/Importer/Rasterizer/RasterizerImport.h"

void Engine::Resource::Shader::SetCompiled(const std::string& a_path, const ComPtr<ID3DBlob>& a_cpBlob, EShaderStage a_stage)
{
	m_cpBlob = a_cpBlob;
	m_byteCode = Import::CreateShaderByteCode(m_cpBlob.Get());
	m_stage = a_stage;
	m_path = a_path;
}

void Engine::Resource::Shader::Release()
{
	m_cpBlob.Reset();
	m_byteCode = {};
	m_path.clear();
	m_stage = EShaderStage::Unknown;
}

const D3D12_SHADER_BYTECODE& Engine::Resource::Shader::GetByteCode() const
{
	return m_byteCode;
}

ID3DBlob* Engine::Resource::Shader::Get() const
{
	return m_cpBlob.Get();
}
