#include "BoidSpatialSteeringSystem.h"


#include "Engine/ECS/World/World.h"

#include "Application/Components/Transform/LocalTransformComponent.h"
#include "Application/Components/Movement/DesiredVelocityComponent.h"
#include "Application/Components/Boid/Spatial/BoidSpatialComponent.h"
#include "Application/Components/Boid/Spatial/BoidSpatialSteeringParamsComponent.h"

#include "Application/WorldResource/Boid/BoidSpatialPartitioning.h"

namespace App::System
{

	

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

			int _radius = _params.gridRadius;
			auto _centerGrid = _spatialComp.gridPos;

			for (int _x = -_radius; _x <= _radius; ++_x)
			{
				for (int _y = -_radius; _y <= _radius; ++_y)
				{
					for (int _z = -_radius; _z <= _radius; ++_z)
					{
						const auto _gridPos = _centerGrid + Math::Vector3(_x, _y, _z);

						const auto& _entries = _spatial.GetGridEntries(_gridPos);

						for (const auto& _entry : _entries)
						{
							// 近傍探索
							const Math::Vector3 _offset = _trsComp.pos - _entry.pos;
							const float _distanceSq = _offset.LengthSquared();
							// 同一座標(自分自身を含む)は方向を求められないので無視
							if (_distanceSq <= 0.000001f) continue;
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

			if (_separationCount > 0)
			{
				_separation /= static_cast<float>(_separationCount);
			}

			// グリッド内に自分以外の情報があるのなら Alignment / Cohesion を平均化
			if (_neighborCount > 0)
			{
				const float _neighborInv = 1.0f / static_cast<float>(_neighborCount);

				// Alignment : 周囲の平均速度との差
				_alignment *= _neighborInv;
				_alignment -= _velComp.value;

				// Cohesion : 周囲の平均位置へ向かう方向
				_cohesion *= _neighborInv;
				_cohesion -= _trsComp.pos;
			}



			// Steering を合成
			Math::Vector3 _steering = {};
			_steering += _separation * _params.separationWeight;
			_steering += _alignment * _params.alignmentWeight;
			_steering += _cohesion * _params.cohesionWeight;

			// Steering の最大値を制限する(分離・結合・Seek で吹き飛ぶのを防ぐ)
			if (_steering.LengthSquared() > _params.maxSteeringForce * _params.maxSteeringForce)
			{
				_steering.Normalize();
				_steering *= _params.maxSteeringForce;
			}

			// 速度の更新
			_velComp.value += _steering * a_ctx.dt;

			// 最大速度制限 : Seek 以外の力でも速度は上がるので、最終的な速度にも掛ける
			if (_velComp.value.LengthSquared() > _params.maxSpeed * _params.maxSpeed)
			{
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