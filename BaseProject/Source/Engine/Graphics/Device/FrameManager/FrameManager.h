#pragma once

namespace Engine::Graphics
{
	/// <summary>
	/// フレームごとのリソース
	/// </summary>
	struct FrameResource
	{
		ComPtr<ID3D12CommandAllocator> cpAllocator = nullptr;
		UINT64                         fenceValue = 0;
	};

	/// <summary>
	/// フレームインデックス・フェンス・GPU同期を一元管理
	/// </summary>
	class FrameManager
	{
	public:

		/// <summary>
		/// 初期化
		/// </summary>
		void Init(D3D12::Device* a_pDevice);

		/// <summary>
		/// 解放 : WaitForAllしてから各リソースを解放
		/// </summary>
		void Release();

		/// <summary>
		/// フレーム開始 : 前フレームのGPU完了を待ってアロケーターをリセット
		/// </summary>
		void BeginFrame();

		/// <summary>
		/// フレーム終了 : フェンスにシグナルを送る
		/// </summary>
		void EndFrame(D3D12::CommandQueue* a_pQueue);

		/// <summary>
		/// GPU完了を待つ（フレーム指定）
		/// </summary>
		void WaitForFrame();

		/// <summary>
		/// GPU完了を待つ（全フレーム）
		/// </summary>
		void WaitForAll();

		// ---- アクセサ ----
		UINT                    GetCPUFrameIndex()     const;
		ID3D12CommandAllocator* GetCurrentAllocator()  const;

		/// <summary>
		/// 最後にシグナルを送った値
		/// 記録中のフレームはまだシグナルされていないため、この値には含まれない
		/// </summary>
		UINT64                  GetCurrentFenceValue() const;

		/// <summary>
		/// GPUが実際に完了させた値
		/// これ以下のフェンス値でタグ付けされたリソースは解放して良い
		/// </summary>
		UINT64                  GetCompletedFenceValue() const;

		/// <summary>
		/// 記録中のフレームの終わりにシグナルされる予定の値
		/// 今フレームで参照されうるリソースの遅延解放タグに使う
		/// </summary>
		UINT64                  GetNextFenceValue() const;

	private:

		// GPU同期待ち用フェンス
		ComPtr<D3D12::Fence>   m_cpFence = nullptr;		// フェンス本体
		HANDLE          m_fenceEvent = nullptr;		// イベント
		UINT64          m_currentFenceValue = 0;	// 現在の値

		// フレーム
		UINT            m_cpuFrameIndex = 0;						// 現在のフレームインデックス
		FrameResource   m_frameResources[CPU_FRAME_COUNT] = {};		// フレームごとのデータ
	};	
}
