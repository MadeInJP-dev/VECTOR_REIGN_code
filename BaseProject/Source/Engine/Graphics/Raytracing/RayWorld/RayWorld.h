#pragma once
#include "Engine/Graphics/Raytracing/DynamicRaytracingData.h"
#include "Engine/Graphics/Raytracing/RayWorld/RayInstance.h"


namespace Engine
{
	namespace ECS
	{
		class World;
	}
}

namespace Engine::Graphics::D3D12
{
	class DescriptorHeapManager;
}

namespace Engine::Graphics::Raytracing
{
	class TLAS;

	class RayWorld
	{
	public:

		RayWorld();
		~RayWorld();

		/// <summary>モデルとワールド行列を登録して内部でインスタンスに返還</summary>
		void Register(
			const Math::Matrix& a_worldMat,
			const Engine::Handle<Engine::Resource::Model>& a_modelHandle,
			const Math::Color& a_colorScale,
			const Math::Vector3& a_emissiveScale,
			const Math::Vector3& a_emissiveAdd = { 0,0,0 }
		);
		void Register(
			ECS::World& a_world,
			const Math::Matrix& a_worldMat,
			const Engine::Handle<Engine::Resource::Model>& a_modelHandle,
			const Handle<DynamicRaytracingData>& a_dynamicData,
			const RangeHandle<Resource::NodePoseMatrix>& a_nodeposeMatVec,
			const Math::Color& a_colorScale,
			const Math::Vector3& a_emissiveScale,
			const Math::Vector3& a_emissiveAdd = { 0,0,0 }
		);

		/// <summary>初期化</summary>
		void Init(
			Graphics::D3D12::Device* a_pDevice,
			Graphics::D3D12::DescriptorHeapManager* a_pHeapManager,
			Graphics::D3D12::GraphicsCommandList* a_pCmdList,
			Resource::ResourceManager* a_pResourceManager
		);

		/// <summary>登録されたモデルのメッシュ・マテリアル・テクスチャを引く先(借り物)</summary>
		void SetResourceManager(Resource::ResourceManager* a_pResourceManager) { m_pResourceManager = a_pResourceManager; }

		/// <summary>解放</summary>
		void Release();

		/// <summary>
		/// レイトレワールド構築
		/// 毎フレーム構築。a_frameIndex は今のCPUフレーム番号(TLASのインスタンス区画の選択に使う)
		/// </summary>
		void Commit(Graphics::D3D12::GraphicsCommandList* a_pCmdList, UINT a_frameIndex);

		/// <summary>インスタンスのクリア</summary>
		void Clear();

		/// <summary>TLASアドレス取得</summary>
		D3D12_GPU_VIRTUAL_ADDRESS GetTLAS() const;

		Handle<Graphics::D3D12::SRV> GetInstanceBufferSRV() const;
		Handle<Graphics::D3D12::SRV> GetMaterialBufferSRV() const;

		/// <summary>インスタンス取得</summary>
		const std::vector<Instance>& GetInstanceVec() const { return m_instanceVec; }
	private:

		int GetTexHeapIndex(const Handle<Resource::Texture>& a_handle) const;

	private:

		// GPU送信用データ
		Engine::Graphics::D3D12::StaticStructuredBuffer<InstanceData> m_instanceDataBuffer;
		std::vector<InstanceData> m_instanceDataVec = {};
		Engine::Graphics::D3D12::StaticStructuredBuffer<Material>     m_materialDataBuffer;
		std::vector<Material> m_materialVec = {};

		// ビューの置き場(借り物)。実体は GraphicsEngine が持っている
		Graphics::D3D12::DescriptorHeapManager* m_pHeapManager = nullptr;

		// リソースの持ち主(借り物)。実体は MainEngine が持っている
		Resource::ResourceManager* m_pResourceManager = nullptr;

		std::vector<Instance> m_instanceVec = {};		// レイトレワールドインスタンス
		std::unique_ptr<TLAS> m_upTLAS = nullptr;		// レイトレワールドTLAS

		// 更新
		bool m_isCommit = false;		// コミットされたかどうか
		bool m_isDirty = false;
	};
}