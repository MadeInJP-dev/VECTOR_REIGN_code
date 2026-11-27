#include "BoidSpatialPartitioning.h"
namespace App::WorldResource
{
	void App::WorldResource::BoidSpatialPartitioning::Init(const Math::Vector3& a_origin, float a_sideLength, const Math::Vector3& a_spatialSizs)
	{
		m_centerPos = a_origin;
		m_gridSideLength = a_sideLength;
		m_gridCount = a_spatialSizs;

		// グリッド数
		const size_t _totalGridCount =
			static_cast<size_t>(m_gridCount.x) *
			static_cast<size_t>(m_gridCount.y) *
			static_cast<size_t>(m_gridCount.z);

		// バッファのメモリ確保
		m_grids.resize(_totalGridCount);
		m_gridCounts.resize(_totalGridCount);
		m_gridWriteOffsets.resize(_totalGridCount);
		
	}
	void BoidSpatialPartitioning::EntriesClear(size_t a_size)
	{
		m_inputEntries.clear();
		m_entries.clear();

		m_inputEntries.reserve(a_size);
		m_entries.reserve(a_size);
	}
	size_t BoidSpatialPartitioning::Register(const Math::Vector3& a_worldPos, const Math::Vector3& a_velocity)
	{
		const size_t _index = GetGridIndex(a_worldPos);

		m_inputEntries.push_back({a_worldPos,a_velocity,_index});

		return _index;
	}
	void BoidSpatialPartitioning::Build()
	{
		CountEntries();									// グリッドごとのエントリー数を作成
		CalculateOffsets();								// 結果書き込み位置を計算
		m_entries.resize(m_inputEntries.size());		// 結果バッファを確保
		ScatterEntries();								// 結果に配置
	}
	std::span<const BoidSpatialPartitioning::Entry> BoidSpatialPartitioning::GetGridEntries(size_t a_gridIndex) const
	{
		if (m_grids.size() < a_gridIndex)
		{
			ENGINE_LOG("グリッドサイズより大きい");

		}
		const Grid& _grid = m_grids[a_gridIndex];
		if (_grid.count == 0) return{};
		return std::span<const BoidSpatialPartitioning::Entry>(m_entries.data() + _grid.startIndex, _grid.count);
	}
	void BoidSpatialPartitioning::GetNeighborEntries(
		size_t a_girdIndex,
		int a_radius,
		std::vector<std::span<const Entry>>& a_outEntries
	) const
	{
		a_outEntries.clear();

		size_t _centerX, _centerY, _centerZ;
		GetGridCoord(a_girdIndex, _centerX, _centerY, _centerZ);

		for (int _z = -a_radius; _z <= a_radius; ++_z)
		{
			for(int _y = -a_radius; _y <= a_radius; ++_y)
			{
				for (int _x = -a_radius; _x <= a_radius; ++_x)
				{
					const int _girdX = static_cast<int>(_centerX) + _x;
					const int _girdY = static_cast<int>(_centerY) + _y;
					const int _girdZ = static_cast<int>(_centerZ) + _z;

					// 空間範囲外を除外
					if (_girdX < 0 || _girdY < 0 || _girdZ < 0 ||
						_girdX >= static_cast<int>(m_gridCount.x) ||
						_girdY >= static_cast<int>(m_gridCount.y) ||
						_girdZ >= static_cast<int>(m_gridCount.z))
					{
						continue;
					}

					// グリッドのインデックスを求める
					const size_t _neighborIndex =
						_girdX +
						_girdY * static_cast<size_t>(m_gridCount.x) +
						_girdZ * static_cast<size_t>(m_gridCount.x) *
						static_cast<size_t>(m_gridCount.y);

					a_outEntries.push_back(
						GetGridEntries(_neighborIndex)
					);
				}
			}
		}
	}
	size_t BoidSpatialPartitioning::GetGridIndex(const Math::Vector3& a_worldPos) const
	{
		// ワールド座標からグリッド座標へ変換
		const Math::Vector3 _gridPos = (a_worldPos - m_centerPos) / m_gridSideLength + m_gridCount * 0.5f;

		// グリッド範囲内に収める
		const size_t _x = static_cast<size_t>(std::clamp(static_cast<int>(_gridPos.x), 0, static_cast<int>(m_gridCount.x) - 1));
		const size_t _y = static_cast<size_t>(std::clamp(static_cast<int>(_gridPos.y), 0, static_cast<int>(m_gridCount.y) - 1));
		const size_t _z = static_cast<size_t>(std::clamp(static_cast<int>(_gridPos.z), 0, static_cast<int>(m_gridCount.z) - 1));

		// 3次元インデックスを1次元に変換
		return _x +
			_y * static_cast<size_t>(m_gridCount.x) +
			_z * static_cast<size_t>(m_gridCount.x) *
			static_cast<size_t>(m_gridCount.y);
	}
	void BoidSpatialPartitioning::GetGridCoord(size_t a_gridIndex, size_t& a_outX, size_t& a_outY, size_t& a_outZ) const
	{
		const size_t _gridX = static_cast<size_t>(m_gridCount.x);
		const size_t _gridY = static_cast<size_t>(m_gridCount.y);

		a_outX = a_gridIndex % _gridX;
		a_outY = (a_gridIndex / _gridX) % _gridY;
		a_outZ = a_gridIndex / (_gridX * _gridY);
	}
	// 範囲外なら false。成功したら a_outIndex に隣のセル番号を入れる
	bool BoidSpatialPartitioning::GetNeighborIndex(uint32_t a_gridIndex, int a_offsetX, int a_offsetY, int a_offsetZ, size_t& a_outIndex) const
	{
		size_t _centerX, _centerY, _centerZ;
		GetGridCoord(a_gridIndex, _centerX, _centerY, _centerZ);

		return GetGridIndexFromCoord(
			static_cast<int>(_centerX) + a_offsetX,
			static_cast<int>(_centerY) + a_offsetY,
			static_cast<int>(_centerZ) + a_offsetZ,
			a_outIndex);
	}
	bool BoidSpatialPartitioning::GetGridIndexFromCoord(int a_x, int a_y, int a_z, size_t& a_outIndex) const
	{
		const int _countX = static_cast<int>(m_gridCount.x);
		const int _countY = static_cast<int>(m_gridCount.y);
		const int _countZ = static_cast<int>(m_gridCount.z);

		if (a_x < 0 || a_x >= _countX ||
			a_y < 0 || a_y >= _countY ||
			a_z < 0 || a_z >= _countZ)
		{
			return false;
		}

		// 範囲内を確かめてから size_t にする
		a_outIndex = static_cast<size_t>(a_x)
			+ static_cast<size_t>(a_y) * static_cast<size_t>(_countX)
			+ static_cast<size_t>(a_z) * static_cast<size_t>(_countX) * static_cast<size_t>(_countY);
		return true;
	}
	void BoidSpatialPartitioning::CountEntries()
	{
		// カウントバッファをすべて０でクリア
		std::fill(m_gridCounts.begin(), m_gridCounts.end(), 0);

		// グリッドごとに何体のボイドがいるか数える
		for (const auto& _entry : m_inputEntries)
		{
			++m_gridCounts[_entry.gridIndex];
		}
	}
	void BoidSpatialPartitioning::CalculateOffsets()
	{
		size_t _offset = 0;

		// カウント数分ごとにスタートインデックスを作成
		for (size_t _i = 0; _i < m_grids.size(); ++_i)
		{
			m_grids[_i].startIndex = _offset;
			m_grids[_i].count = m_gridCounts[_i];

			// 次のためにカウント分進める
			_offset += m_gridCounts[_i];
		}
	}
	void BoidSpatialPartitioning::ScatterEntries()
	{
		// 書き込み位置を初期化
		for (size_t _i = 0; _i < m_grids.size(); ++_i)
		{
			m_gridWriteOffsets[_i] = m_grids[_i].startIndex;
		}

		// グリッドごとに仕分け
		for (const Entry& _entry : m_inputEntries)
		{
			const size_t _gridIndex = _entry.gridIndex;
			const size_t _wirteIndex = m_gridWriteOffsets[_gridIndex]++;

			m_entries[_wirteIndex] = _entry;
		}

	}
}