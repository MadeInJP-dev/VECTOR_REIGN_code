#include "BoidSpatialPartitioning.h"
namespace App::WorldResource
{
	void App::WorldResource::BoidSpatialPartitioning::Init(const Math::Vector3& a_origin, float a_sideLength, const Math::Vector3& a_spatialSizs)
	{
		m_spatial.clear();
		m_centerPos = a_origin;
		m_girdSideLength = a_sideLength;
		m_gridSize = a_spatialSizs;

		// 空間のメモリ確保
		m_spatial.resize(static_cast<size_t>(a_spatialSizs.x));
		for (auto& _y : m_spatial)
		{
			_y.resize(static_cast<size_t>(a_spatialSizs.y));
			for (auto& _z : _y)
			{
				_z.resize(static_cast<size_t>(a_spatialSizs.z));
			}
		}
		size_t _memSize = sizeof(Grid) * static_cast<size_t>(a_spatialSizs.x * a_spatialSizs.y * a_spatialSizs.z);
		ENGINE_LOG("ボイド空間のメモリ確保 : %f byte",static_cast<float>(_memSize));
	}
	void BoidSpatialPartitioning::EntriesClear(size_t a_size)
	{
		for (auto& _x : m_spatial)
		{
			for (auto& _y : _x)
			{
				for (auto& _z : _y)
				{
					_z.entries.clear();
					_z.entries.reserve(a_size);
				}
			}
		}
	}
	Math::Vector3 BoidSpatialPartitioning::Register(const Math::Vector3& a_worldPos, const Math::Vector3& a_velocity)
	{
		// ワールド座標からグリッド座標へ変換
		const Math::Vector3 _gridPos = (a_worldPos - m_centerPos) / m_girdSideLength + m_gridSize * 0.5f;

		// 配列上の座標を求める
		const int _x = static_cast<int>(std::floor(_gridPos.x));
		const int _y = static_cast<int>(std::floor(_gridPos.y));
		const int _z = static_cast<int>(std::floor(_gridPos.z));

		if (_x < 0 || _x >= static_cast<int>(m_spatial.size()))
			return { -1, -1, -1 };

		if (_y < 0 || _y >= static_cast<int>(m_spatial[_x].size()))
			return { -1, -1, -1 };

		if (_z < 0 || _z >= static_cast<int>(m_spatial[_x][_y].size()))
			return { -1, -1, -1 };

		// 登録
		m_spatial[_x][_y][_z].entries.push_back({ a_worldPos, a_velocity });

		return {
			static_cast<float>(_x),
			static_cast<float>(_y),
			static_cast<float>(_z)
		};
	}
	uint32_t BoidSpatialPartitioning::RegisterToGrid(const Math::Vector3& a_worldPos, const Math::Vector3& a_velocity)
	{
		// ワールド座標からグリッド座標へ変換
		const Math::Vector3 _gridPos = (a_worldPos - m_centerPos) / m_girdSideLength + m_gridSize * 0.5f;
		
		uint32_t _index = _gridPos.x + _gridPos.y * m_gridSize.x + _gridPos.z * m_gridSize.x * m_gridSize.y;



		return _index;
	}
}