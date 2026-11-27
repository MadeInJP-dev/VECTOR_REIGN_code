#include "BoidSpatialSteeringSystem.h"


#include "Engine/ECS/World/World.h"

#include "Application/Components/Transform/LocalTransformComponent.h"
#include "Application/Components/Movement/DesiredVelocityComponent.h"
#include "Application/Components/Boid/Spatial/BoidSpatialComponent.h"
#include "Application/Components/Boid/Spatial/BoidSpatialSteeringParamsComponent.h"

#include "Application/WorldResource/Boid/BoidSpatialPartitioning.h"

namespace App::System
{
	// 目標速度を作る
	Math::Vector3 CalculateDesiredVelocity(
		const Math::Vector3& a_dir,					// 方向
		float a_maxSpeed,							// 最大スピード
		const Math::Vector3& a_currentVelocity		// 現在の移動ベクトル
	)
	{
		if (a_dir.LengthSquared() <= 0.000001f) return {};
		
		Math::Vector3 _desiredVelocity = a_dir;
		_desiredVelocity.Normalize();
		_desiredVelocity *= a_maxSpeed;

		return _desiredVelocity - a_currentVelocity;
	}

	// 境界線反発力を作成
	Math::Vector3 CalcBoundaryForce(
		float a_margin,					// 境界線ととっておきたい距離
		const Math::Vector3& a_pos		// 自身の座標
	)
	{
		Math::Vector3 _boundary = {};

		static float _boxSize = 100.0f;
		const Math::Vector3 _min = {-_boxSize,-_boxSize,-_boxSize };
		const Math::Vector3 _max = { _boxSize,_boxSize,_boxSize };

		// X軸
		if (a_pos.x < _min.x + a_margin)
		{
			_boundary.x += 1.0f - (a_pos.x - _min.x) / a_margin;
		}
		else if (a_pos.x > _max.x - a_margin)
		{
			_boundary.x -= 1.0f - (_max.x - a_pos.x) / a_margin;
		}
		// X軸
		if (a_pos.y < _min.y + a_margin)
		{
			_boundary.y += 1.0f - (a_pos.y - _min.y) / a_margin;
		}
		else if (a_pos.y > _max.y - a_margin)
		{
			_boundary.y -= 1.0f - (_max.y - a_pos.y) / a_margin;
		}
		// Z軸
		if (a_pos.z < _min.z + a_margin)
		{
			_boundary.z += 1.0f - (a_pos.z - _min.z) / a_margin;
		}
		else if (a_pos.z > _max.z - a_margin)
		{
			_boundary.z -= 1.0f - (_max.z - a_pos.z) / a_margin;
		}

		return _boundary;
	}
	

	// 群れの操舵(分離・整列・結合・目標への追従)から目標速度を作る
	void RunBoidSteering(
		Engine::ECS::Chunk*,
		uint32_t a_count,
		const Engine::ECS::SystemContext& a_ctx,
		std::span<const Component::BoidSpatialSteeringParamsComponent> a_paramsArray,
		std::span<const Component::LocalTransformComponent> a_trsArray,
		std::span<const Component::BoidSpatialComponent> a_spatialArray,
		std::span<Component::DesiredVelocityComponent> a_velArray)
	{
		// ボイド空間を読み取り
		const WorldResource::BoidSpatialPartitioning& _spatial = a_ctx.pWorld->GetResource<WorldResource::BoidSpatialPartitioning>();

		for (uint32_t _i = 0; _i < a_count; ++_i)
		{
			const Component::BoidSpatialSteeringParamsComponent& _params = a_paramsArray[_i];
			const Component::LocalTransformComponent& _trsComp = a_trsArray[_i];
			const Component::BoidSpatialComponent& _spatialComp = a_spatialArray[_i];
			Component::DesiredVelocityComponent& _velComp = a_velArray[_i];

			Math::Vector3 _separation = {};	// すべての反発を合成する
			Math::Vector3 _alignment = {};	// 周囲の進行ベクトル
			Math::Vector3 _cohesion = {};	// ボイドの中心

			uint32_t _neighborCount = 0;
			uint32_t _separationCount = 0;

			const int _radius = static_cast<int>(_params.gridRadius);

			// 自分のいるセルの座標は1体につき1回だけ求める(割り算が重いため)
			size_t _centerX, _centerY, _centerZ;
			_spatial.GetGridCoord(_spatialComp.gridIndex, _centerX, _centerY, _centerZ);
			const int _cellX = static_cast<int>(_centerX);
			const int _cellY = static_cast<int>(_centerY);
			const int _cellZ = static_cast<int>(_centerZ);

			// 分離・近傍のうち広いほうの距離の2乗。これより遠い相手は計算しない
			const float _searchDistance = (std::max)(_params.separationDistance, _params.neighborDistance);
			const float _searchDistanceSq = _searchDistance * _searchDistance;

			// 近傍探査
			for (int _z = -_radius; _z <= _radius; ++_z)
			{
				for (int _y = -_radius; _y <= _radius; ++_y)
				{
					for (int _x = -_radius; _x <= _radius; ++_x)
					{
						// グリッドのインデックスを求める(範囲外のセルは飛ばす)
						size_t _neighborIndex = 0;
						if (!_spatial.GetGridIndexFromCoord(_cellX + _x, _cellY + _y, _cellZ + _z, _neighborIndex)) continue;

						// グリッド内のエントリを取得
						for (auto& _entry : _spatial.GetGridEntries(_neighborIndex))
						{
							// 近傍探索
							const Math::Vector3 _offset = _trsComp.pos - _entry.pos;
							const float _distanceSq = _offset.LengthSquared();
							// 同一座標(自分自身を含む)は方向を求められないので無視
							if (_distanceSq <= 0.000001f) continue;
							// どちらの範囲にも入らない相手は sqrt の前に弾く(27 セルの候補の大半はここで落ちる)
							if (_distanceSq >= _searchDistanceSq) continue;
							const float _distance = std::sqrt(_distanceSq);

							// 近すぎるボイドを押し返す
							if (_distance < _params.separationDistance)
							{
								const Math::Vector3 _dir = _offset / _distance;
								const float _ratio = (_params.separationDistance - _distance) / _params.separationDistance;
								_separation += _dir * (_ratio * _ratio);
								++_separationCount;
							}

							// 周囲の個体と軍隊として行動する
							if (_distance < _params.neighborDistance)
							{
								_alignment += _entry.velocity;
								_cohesion += _entry.pos;
								++_neighborCount;
							}
						}
					}
				}
			}

			// 近傍探査結果のベクトルを求める
			_separation = CalculateDesiredVelocity(
				_separation,
				_params.maxSpeed,
				_velComp.value
			);

			_alignment = CalculateDesiredVelocity(
				_alignment,
				_params.maxSpeed,
				_velComp.value
			);

			// Cohesion : 周囲の平均位置へ向かう向き。目標速度にする前に「平均 − 自分」にする
			if (_neighborCount > 0)
			{
				_cohesion = _cohesion / static_cast<float>(_neighborCount) - _trsComp.pos;
			}
			_cohesion = CalculateDesiredVelocity(
				_cohesion,
				_params.maxSpeed,
				_velComp.value
			);

			// 境界線からの反発力を求める
			auto _boundary = CalculateDesiredVelocity(
				CalcBoundaryForce(_params.margin, _trsComp.pos),
				_params.maxSpeed,
				_velComp.value
			);

			// Steering を合成
			Math::Vector3 _steering = {};
			_steering += _separation * _params.separationWeight;
			_steering += _alignment * _params.alignmentWeight;
			_steering += _cohesion * _params.cohesionWeight;
			_steering += _boundary * _params.boundaryWeight;

			// Steering の最大値を制限する(分離・結合・Seek で吹き飛ぶのを防ぐ)
			if (_steering.LengthSquared() > _params.maxSteeringForce * _params.maxSteeringForce)
			{
				_steering.Normalize();
				_steering *= _params.maxSteeringForce;
			}

			// 速度の更新
			_velComp.value += _steering * a_ctx.dt;

			// 速度制限
			if (_velComp.value.LengthSquared() < _params.minSpeed * _params.minSpeed)
			{
				// 下限
				_velComp.value.Normalize();
				_velComp.value *= _params.minSpeed;
			}
			else if (_velComp.value.LengthSquared() > _params.maxSpeed * _params.maxSpeed)
			{
				// 上限
				_velComp.value.Normalize();
				_velComp.value *= _params.maxSpeed;
			}
		}
	}

	void App::System::BoidSpatialSteeringSystem::Init(Engine::ECS::World& a_world)
	{
		a_world.ActiveTask<
			const Component::BoidSpatialSteeringParamsComponent,
			const Component::LocalTransformComponent,
			const Component::BoidSpatialComponent,
			Component::DesiredVelocityComponent>(
				Engine::ECS::ESystemPhase::PreUpdate,
				"BoidSpatialSteeringSystem",
				RunBoidSteering
			).OnWorker()
			.After("BoidRegisterSpatialSystem")
			.ReadsResource<WorldResource::BoidSpatialPartitioning>();
	};
}