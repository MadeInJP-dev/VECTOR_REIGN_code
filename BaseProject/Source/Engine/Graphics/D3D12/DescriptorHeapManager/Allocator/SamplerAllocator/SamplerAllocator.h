#pragma once

namespace Engine::Graphics::D3D12
{
	class SamplerAllocator
	{
	public:

		/// <summary>生成</summary>
		bool Create(
			Engine::Graphics::D3D12::DescriptorHeap<D3D12_DESCRIPTOR_HEAP_TYPE_SAMPLER>* a_pHeap
		);

		/// <summary>解放</summary>
		void Release();

		/// <summary>ビュー作成割り当て</summary>
		Engine::Handle<SamplerTag> Allocate(
			Graphics::D3D12::Device* a_pDevice,
			const D3D12_SAMPLER_DESC& a_desc
		);

		/// <summary>ビュー消去</summary>
		void Remove(Engine::Handle<SamplerTag> a_handle);

		// ハンドル取得
		D3D12_CPU_DESCRIPTOR_HANDLE GetCPU(const Engine::Handle<SamplerTag>& a_handle) const;
		D3D12_GPU_DESCRIPTOR_HANDLE GetGPU(const Engine::Handle<SamplerTag>& a_handle) const;

	private:

		// 参照元ヒープ
		Engine::Graphics::D3D12::DescriptorHeap<D3D12_DESCRIPTOR_HEAP_TYPE_SAMPLER>* m_pHeap = nullptr;

		// 使用ハンドル行列
		std::vector<Engine::Resource::Generation> m_genVec = {};
		std::queue<Engine::Resource::Index> m_indexQueue;
	};
}