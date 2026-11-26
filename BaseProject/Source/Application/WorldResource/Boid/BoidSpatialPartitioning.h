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
		};

		/// <summary>
		/// グリッド一つ分
		/// </summary>
		struct Grid
		{
			// グリッド内のボイド情報
			std::vector<Entry> entries;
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
		/// 各グリッド内の配列を消去 : メモリは確保しておく
		/// </summary>
		void EntriesClear(size_t a_size);

		/// <summary>
		/// グリッド空間内に登録
		/// </summary>
		/// <param name="a_worldPos">ワールド座標</param>
		/// <param name="a_velocity">移動方向ベクトル</param>
		/// <returns>縦横奥の座標を返す : 各配列の添え字</returns>
		Math::Vector3 Register(const Math::Vector3& a_worldPos, const Math::Vector3& a_velocity);


		uint32_t RegisterToGrid(const Math::Vector3& a_worldPos, const Math::Vector3& a_velocity);

		void PrefixSum();


		const Math::Vector3& GetOrigin()const { return m_centerPos; }

		const std::vector<Entry>& GetGridEntries(const Math::Vector3& a_gridPos) const
		{

			if (a_gridPos.x < 0 || a_gridPos.y < 0 || a_gridPos.z < 0) 
			{
				static std::vector<Entry> _sEntries;
				return _sEntries;
			};
			return m_spatial[a_gridPos.x][a_gridPos.y][a_gridPos.z].entries;
		}

		/// <summary>
		/// 登録用のバッファをクリア
		/// </summary>
		void EntriesClear(size_t a_size);

		/// <summary>
		/// グリッド空間にボイドを登録
		/// </summary>
		/// <param name="a_worldPos">ワールド座標</param>
		/// <param name="a_velocity">現在のベクトル</param>
		void RegisterBoid(const Math::Vector3& a_worldPos, const Math::Vector3& a_velocity);

		/// <summary>
		/// グリッドごとにエントリーを再配置する
		/// </summary>
		void Build();

	private:

		// 空間の中心座標
		Math::Vector3 m_centerPos = {};

		// グリッド全体のXYZ軸の長さ
		Math::Vector3 m_gridSize = {};

		// 一辺の長さ : グリッドは正方形
		float m_girdSideLength = 0.0f;

		// グリッド空間
		std::vector<std::vector<std::vector<Grid>>> m_spatial = {};

		// プレフィックスサムとスキャッター方式
		struct Sell
		{
			size_t startIndex = 0;
			size_t count = 0;
		};

		
		std::vector<Entry> m_entries;		// 全Boid情報
		std::vector<Grid> m_grids;			// 全グリッド情報
		std::vector<size_t> m_gridCounts;	// グリッドごとの個体数
		std::vector<size_t> m_gridOffsets;	// グリッドごとの書き込み開始位置
		std::vector<size_t> m_gridWriteOffsets;	// Scatter時の書き込み位置

		// 空間情報
		//Math::Vector3 m_centerPos = {};
		//Math::Vector3 m_gridSize = {};
		Math::Vector3 m_gridCount = {};

		//float m_gridSideLength = 0.0f;
	};
}