#pragma once
namespace App::WorldResource
{
	/// <summary>
	/// ボイドの近傍探査用空間分割リソース
	/// </summary>
	class BoidSpatialPartitioning
	{
	public:

		/// <summary>
		/// ボイドの動きに必要なベクトル情報のバッファ
		/// </summary>
		struct Entry
		{
			Math::Vector3 pos;
			Math::Vector3 velocity;

			size_t gridIndex;
		};

		/// <summary>
		/// グリッド一つ分
		/// </summary>
		struct Grid
		{
			size_t startIndex = 0;
			size_t count = 0;
		};

	public:

		/// <summary>
		/// 空間分割初期化
		/// </summary>
		/// <param name="a_origin">中心ワールド座標</param>
		/// <param name="a_sideLength">グリッドの一辺の長さ</param>
		/// <param name="a_spatialSizs">空間全体のサイズ</param>
		void Init(
			const Math::Vector3& a_origin,
			float a_sideLength,
			const Math::Vector3& a_spatialSizs = {100,100,100}
		);

		/// <summary>
		/// 登録用のバッファをクリア
		/// </summary>
		void EntriesClear(size_t a_size);

		/// <summary>
		/// グリッド空間にボイドを登録
		/// </summary>
		/// <param name="a_worldPos">ワールド座標</param>
		/// <param name="a_velocity">現在のベクトル</param>
		size_t Register(const Math::Vector3& a_worldPos, const Math::Vector3& a_velocity);

		/// <summary>
		/// グリッドごとにエントリーを再配置する
		/// </summary>
		void Build();

		/// <summary>
		/// 指定グリッドのEntry配列を取得
		/// </summary>
		std::span<const Entry> GetGridEntries(size_t a_gridIndex) const;

		/// <summary>
		/// 中心グリッドから指定した半径分の配列を取得
		/// </summary>
		void GetNeighborEntries(size_t a_girdIndex,int a_radius,std::vector<std::span<const Entry>>& a_outEntries) const;

		/// <summary>
		/// グリッドインデックスから特定のずれ分グリッド上でずれた位置のインデックスを返す
		/// </summary>
		bool GetNeighborIndex(
			uint32_t a_gridIndex,
			int a_radiusX,
			int a_radiusY,
			int a_radiusZ,
			size_t& a_outIndex
		) const;

		/// <summary>
		/// グリッドインデックスから三次元場の座標を出す
		/// </summary>
		void GetGridCoord(
			size_t a_gridIndex,
			size_t& a_outX,
			size_t& a_outY,
			size_t& a_outZ) const;

		/// <summary>
		/// 三次元のグリッド座標から一次元のインデックスを求める。範囲外なら false
		/// </summary>
		bool GetGridIndexFromCoord(int a_x, int a_y, int a_z, size_t& a_outIndex) const;


	private:
		/// <summary>
		/// ワールド座標から一次元グリッドインデックスを取得
		/// </summary>
		size_t GetGridIndex(const Math::Vector3& a_worldPos) const;

		/// <summary>
		/// 各グリッドの個体数をカウント
		/// </summary>
		void CountEntries();

		/// <summary>
		/// Prefix Sumによって各グリッドの開始位置を計算
		/// </summary>
		void CalculateOffsets();

		/// <summary>
		/// Entryを各グリッドの領域に配置
		/// </summary>
		void ScatterEntries();

	private:


		// バッファ
		std::vector<Entry> m_inputEntries;			// 全Boid情報 : 入力状態
		std::vector<Entry> m_entries;				// 全Boid情報 : 整理後
		std::vector<Grid> m_grids;					// 全グリッド情報

		std::vector<size_t> m_gridCounts;			// グリッドごとの個体数
		std::vector<size_t> m_gridOffsets;			// グリッドごとの書き込み開始位置
		std::vector<size_t> m_gridWriteOffsets;		// Scatter時の書き込み位置

		// 空間情報
		Math::Vector3 m_centerPos = {};
		Math::Vector3 m_gridCount = {};

		float m_gridSideLength = 0.0f;
	};
}