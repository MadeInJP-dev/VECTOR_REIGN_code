#include "DroneFlightSystem.h"

#include "Engine/ECS/World/World.h"

#include "Application/Components/Enemy/DroneFlightComponent.h"
#include "Application/Components/Combat/TargetEntityComponent.h"
#include "Application/Components/Combat/HealthComponent.h"
#include "Application/Components/Movement/DesiredVelocityComponent.h"
#include "Application/Components/Movement/MoveIntentComponent.h"
#include "Application/Components/Physics/ColliderComponent.h"
#include "Application/Components/Transform/LocalTransformComponent.h"
#include "Application/Components/Transform/WorldMatrixComponent.h"
#include "Application/WorldResource/BoundaryResource.h"

#include "Engine/Physics/PhysicsWorld.h"

namespace App::System
{
	//==============================================================================
	// DroneFlightSystem
	//
	// ドローンの上下・周回・姿勢を受け持つ。
	//
	//   上下 : 戦闘中は「相手の足元 + 個体ごとの高さ」、それ以外は地面からの高さを保つ。
	//          どちらも足元と進む先の地面より上に留める。速さは DesiredVelocity の y へ書く
	//          (MovementIntegrationSystem は y をそのまま通すので、加減速はここで付ける)。
	//   周回 : EnemyMoveIntentSystem / CloseCombatIntentSystem が書いた移動入力へ足す。
	//          足を止める場面(間合いの内・撃つ相)では回るだけ、詰めるときは少し膨らむ。
	//   間隔 : 近すぎる味方から離れる。同じ間合いを目指すので、放っておくと重なる。
	//   姿勢 : 機首を相手へ向け、動く向きへ傾き、揺らす。FaceTargetSystem / LookAroundSystem は
	//          この部品を持つものを除外してあるので、向きを書くのはここだけ。
	//
	// ・行ける範囲(BoundaryResource)の外へは出ない。プレイヤーが入れない所へ逃げられると、
	//   撃ち合えないまま残ってしまう。
	// ・地面のレイはメインスレッドで間を置いて撃つ。体数は多くないので味方の総当たりも同じ所で済ませる。
	// ・死亡中は触らない。落とすのは SimpleDeathMotionSystem。
	// ・Update 帯。移動入力を読む EnemyMovementSystem より前に回る。
	//==============================================================================
	namespace
	{
		// 地面を調べる間隔(秒)
		constexpr float GROUND_CHECK_INTERVAL = 0.2f;

		// 地面のレイ : この高さから真下へ撃つ。地面にめり込んでいても表面が取れるように上から撃つ
		constexpr float GROUND_RAY_START_UP = 400.0f;
		constexpr float GROUND_RAY_LENGTH   = 1200.0f;

		// 高さのずれ 1m あたりに出す上下の速さ(1/秒)
		constexpr float CLIMB_GAIN = 1.8f;

		// 向きを変える速さ(FaceTargetSystem と同じ強度)
		constexpr float TURN_RATE = 10.0f;

		// 移動入力がこれより小さければ「足を止めている」とみなして回るだけにする
		constexpr float STOPPED_INTENT = 0.05f;

		// 詰めたり下がったりしている間に足す周回の割合
		constexpr float MOVING_ORBIT_SCALE = 0.35f;

		// 周期から sin の引数へ。周期が 0 以下なら止める
		float WavePhase(float a_time, float a_period, float a_phase)
		{
			return (a_period > 0.0f) ? (DirectX::XM_2PI * a_time / a_period + a_phase) : a_phase;
		}

		// -π..π へ畳んだ角度の差
		float AngleDelta(float a_from, float a_to)
		{
			return std::remainder(a_to - a_from, DirectX::XM_2PI);
		}

		// 真下へレイを撃って地面の高さを取る
		bool CastGroundY(const Engine::Physics::PhysicsWorld& a_physics, Math::Vector3 a_pos, Engine::ECS::Entity a_self, float& a_outY)
		{
			Math::Ray _ray;
			_ray.origin      = { a_pos.x, a_pos.y + GROUND_RAY_START_UP, a_pos.z };
			_ray.direction   = { 0.0f, -1.0f, 0.0f };
			_ray.maxDistance = GROUND_RAY_LENGTH;

			Engine::Physics::RayHit _hit = {};
			const uint32_t _mask = static_cast<uint32_t>(Component::ECollisionLayer::StaticObject);
			if (!a_physics.CastRay(_ray, _mask, a_self, _hit)) return false;

			a_outY = _hit.position.y;
			return true;
		}

		// 地面の高さを更新する(足元と、今の速さで進んだ先の高いほう)
		void UpdateGround(
			const Engine::Physics::PhysicsWorld& a_physics,
			Component::DroneFlightComponent&     a_flight,
			const Math::Vector3&                 a_pos,
			const Math::Vector3&                 a_velocity,
			Engine::ECS::Entity                  a_self,
			float                                a_dt)
		{
			a_flight.groundTimer -= a_dt;
			if (a_flight.groundTimer > 0.0f && a_flight.hasGround) return;
			a_flight.groundTimer = GROUND_CHECK_INTERVAL;

			float _y = 0.0f;
			bool  _hasY = CastGroundY(a_physics, a_pos, a_self, _y);

			const Math::Vector3 _ahead = a_pos + Math::Vector3(a_velocity.x, 0.0f, a_velocity.z) * a_flight.lookAheadTime;
			float _aheadY = 0.0f;
			if (CastGroundY(a_physics, _ahead, a_self, _aheadY))
			{
				_y = _hasY ? (std::max)(_y, _aheadY) : _aheadY;
				_hasY = true;
			}

			if (!_hasY) return;

			a_flight.groundY = _y;
			a_flight.hasGround = true;
		}

		// 個体ごとのばらつきを選ぶ(同じプレハブが同じ動きにならないように)
		void StartDrone(Component::DroneFlightComponent& a_flight, const Math::Quaternion& a_quat)
		{
			a_flight.isStarted   = true;
			a_flight.height      = Math::Random::Float(a_flight.heightMin, a_flight.heightMax);
			a_flight.heightTimer = Math::Random::Float(0.0f, a_flight.heightInterval);
			a_flight.orbitSign   = Math::Random::Sign();
			a_flight.orbitTimer  = Math::Random::Float(a_flight.orbitFlipMin, a_flight.orbitFlipMax);
			a_flight.phase       = Math::Random::Float(0.0f, DirectX::XM_2PI);

			// 出現の向きから始める
			const Math::Vector3 _forward = Math::Vector3::Transform(Math::Vector3(0.0f, 0.0f, 1.0f), a_quat);
			a_flight.yaw = std::atan2(_forward.x, _forward.z);
		}

		/// <summary>
		/// 相手の位置を取る。相手が居なければ false
		/// </summary>
		bool FindTargetPos(Engine::ECS::World& a_world, const Component::TargetEntityComponent& a_target, Math::Vector3& a_outPos)
		{
			bool          _hasTarget = false;
			if (a_target.isFind && a_target.targetEntity != Engine::ECS::Limits::INVALID_ENTITY &&
				a_world.HasComponent<Component::WorldMatrixComponent>(a_target.targetEntity))
			{
				if (const auto* _pWorldMat = a_world.RefData<Component::WorldMatrixComponent>(a_target.targetEntity))
				{
					a_outPos = Math::Matrix(_pWorldMat->worldMat).Translation();
					_hasTarget = true;
				}
			}

			return _hasTarget;
		}

		/// <summary>
		/// 高さと周回の向きを選び直す
		/// </summary>
		void UpdateFlightTimers(Component::DroneFlightComponent& a_flight, float a_dt)
		{
			a_flight.time += a_dt;

			if (a_flight.heightInterval > 0.0f)
			{
				a_flight.heightTimer -= a_dt;
				if (a_flight.heightTimer <= 0.0f)
				{
					a_flight.heightTimer = a_flight.heightInterval;
					a_flight.height = Math::Random::Float(a_flight.heightMin, a_flight.heightMax);
				}
			}

			a_flight.orbitTimer -= a_dt;
			if (a_flight.orbitTimer <= 0.0f)
			{
				a_flight.orbitTimer = Math::Random::Float(a_flight.orbitFlipMin, a_flight.orbitFlipMax);
				a_flight.orbitSign = -a_flight.orbitSign;
			}
		}

		/// <summary>
		/// 周回と味方との間隔を移動入力へ足す
		/// </summary>
		void UpdateMoveIntent(
			Engine::ECS::World& a_world,
			Engine::ECS::Entity a_self,
			const Component::DroneFlightComponent& a_flight,
			const Math::Vector3& a_pos,
			bool a_hasTarget,
			const Math::Vector3& a_targetPos,
			Component::MoveIntentComponent& a_move)
		{
			//----------------------------------------------------------
			// 左右 : 周回と味方との間隔を移動入力へ足す
			//----------------------------------------------------------
			Math::Vector3 _intent = { a_move.value.x, 0.0f, a_move.value.z };

			if (a_hasTarget)
			{
				Math::Vector3 _to = a_targetPos - a_pos;
				_to.y = 0.0f;

				const float _toLenSq = _to.LengthSquared();
				if (_toLenSq > 1e-6f)
				{
					// 左手系 +Z 前方なので、上 × 前 が右になる
					const Math::Vector3 _side = Math::Vector3(0.0f, 1.0f, 0.0f).Cross(_to / std::sqrt(_toLenSq));
					const float _scale = (_intent.LengthSquared() < STOPPED_INTENT * STOPPED_INTENT) ? 1.0f : MOVING_ORBIT_SCALE;
					_intent += _side * (a_flight.orbitSign * a_flight.orbitThrottle * _scale);
				}
			}

			if (a_flight.separationRadius > 0.0f)
			{
				Math::Vector3 _away = {};
				a_world.ForEach<const Component::DroneFlightComponent, const Component::LocalTransformComponent>(
					[&](Engine::ECS::Chunk* a_pOther, uint32_t a_otherCount,
						const Component::DroneFlightComponent* /*a_otherFlight*/,
						const Component::LocalTransformComponent* a_otherTrs)
					{
						for (uint32_t _o = 0; _o < a_otherCount; ++_o)
						{
							if (a_pOther->entityData[_o] == a_self) continue;

							Math::Vector3 _diff = a_pos - Math::Vector3(a_otherTrs[_o].pos);
							_diff.y = 0.0f;

							const float _distSq = _diff.LengthSquared();
							const float _radius = a_flight.separationRadius;
							if (_distSq >= _radius * _radius || _distSq <= 1e-6f) continue;

							// 近いほど強く離れる
							const float _dist = std::sqrt(_distSq);
							_away += (_diff / _dist) * (1.0f - _dist / _radius);
						}
					});
				_intent += _away * a_flight.separationThrottle;
			}

			// 足した結果が 1 を超えたら向きだけ残す
			const float _intentLenSq = _intent.LengthSquared();
			if (_intentLenSq > 1.0f) _intent /= std::sqrt(_intentLenSq);

			a_move.value.x = _intent.x;
			a_move.value.z = _intent.z;
		}

		/// <summary>
		/// 目標の高さへ寄せる。地面より下と範囲の外へは行かない
		/// </summary>
		void UpdateVertical(
			const WorldResource::BoundaryResource* a_pBoundary,
			const Math::Vector3& a_pos,
			bool a_hasTarget,
			const Math::Vector3& a_targetPos,
			float a_dt,
			Component::DroneFlightComponent& a_flight,
			Component::LocalTransformComponent& a_trs,
			Component::DesiredVelocityComponent& a_vel)
		{
			//----------------------------------------------------------
			// 上下 : 目標の高さへ。地面より下へは行かない
			//----------------------------------------------------------
			const float _groundLimit = a_flight.hasGround ? (a_flight.groundY + a_flight.groundClearance) : a_pos.y;

			float _goalY = a_hasTarget
				? (a_targetPos.y + a_flight.height)
				: (_groundLimit + (std::max)(a_flight.height, 0.0f));
			_goalY = (std::max)(_goalY, _groundLimit);
			_goalY += a_flight.bobAmplitude * std::sin(WavePhase(a_flight.time, a_flight.bobPeriod, a_flight.phase));

			if (a_pBoundary)
			{
				_goalY = a_pBoundary->ClampInside({ a_pos.x, _goalY, a_pos.z }).y;
			}

			const float _wantSpeed = std::clamp((_goalY - a_pos.y) * CLIMB_GAIN, -a_flight.climbSpeed, a_flight.climbSpeed);
			const float _speedDiff = _wantSpeed - a_flight.verticalSpeed;
			const float _speedStep = a_flight.climbAccel * a_dt;
			a_flight.verticalSpeed += std::clamp(_speedDiff, -_speedStep, _speedStep);
			a_vel.value.y = a_flight.verticalSpeed;

			// 範囲の外へ出ない(下がっている最中に壁へ当たったときなど)
			if (a_pBoundary)
			{
				const Math::Vector3 _clamped = a_pBoundary->ClampInside(a_pos);
				if (_clamped.x != a_pos.x || _clamped.z != a_pos.z)
				{
					a_trs.pos.x = _clamped.x;
					a_trs.pos.z = _clamped.z;
					a_trs.isDirty = true;
				}
			}
		}

		/// <summary>
		/// 機首を相手へ向け、動く向きへ傾き、揺らす
		/// </summary>
		void UpdateAttitude(
			const Component::DesiredVelocityComponent& a_vel,
			const Math::Vector3& a_pos,
			bool a_hasTarget,
			const Math::Vector3& a_targetPos,
			float a_dt,
			Component::DroneFlightComponent& a_flight,
			Component::LocalTransformComponent& a_trs)
		{
			//----------------------------------------------------------
			// 姿勢
			//----------------------------------------------------------
			// 向き : 相手(居なければ動いている向き)
			Math::Vector3 _faceDir = a_hasTarget ? (a_targetPos - a_pos) : Math::Vector3(a_vel.value.x, 0.0f, a_vel.value.z);
			const float _horizontalLen = std::sqrt(_faceDir.x * _faceDir.x + _faceDir.z * _faceDir.z);

			if (_horizontalLen > 1e-3f)
			{
				const float _goalYaw = std::atan2(_faceDir.x, _faceDir.z);
				a_flight.yaw += AngleDelta(a_flight.yaw, _goalYaw) * (std::min)(TURN_RATE * a_dt, 1.0f);
			}

			// 動く向きへ傾ける : 前へ進むと機首が下がり、横へ動くとそちらの側が下がる
			const float _sinYaw = std::sin(a_flight.yaw);
			const float _cosYaw = std::cos(a_flight.yaw);
			const float _forwardSpeed = a_vel.value.x * _sinYaw + a_vel.value.z * _cosYaw;
			const float _rightSpeed   = a_vel.value.x * _cosYaw - a_vel.value.z * _sinYaw;

			const float _maxTilt = DirectX::XMConvertToRadians(a_flight.maxTiltDeg);
			const float _tiltRad = DirectX::XMConvertToRadians(a_flight.tiltPerSpeed);

			const float _leanPitch = std::clamp(_forwardSpeed * _tiltRad, -_maxTilt, _maxTilt);
			const float _leanRoll  = std::clamp(-_rightSpeed * _tiltRad, -_maxTilt, _maxTilt);

			// 機首を相手へ : 正のピッチで機首が下がる
			const float _aimPitch = a_hasTarget ? (-std::atan2(_faceDir.y, _horizontalLen) * a_flight.pitchToTarget) : 0.0f;

			const float _rate = (std::min)(a_flight.attitudeRate * a_dt, 1.0f);
			a_flight.pitch += (_aimPitch + _leanPitch - a_flight.pitch) * _rate;
			a_flight.roll  += (_leanRoll - a_flight.roll) * _rate;

			// 揺れは寄せた値へ上から足す(寄せると弱まるので)
			const float _wobbleRad = DirectX::XMConvertToRadians(a_flight.wobbleDeg);
			const float _wobbleArg = WavePhase(a_flight.time, a_flight.wobblePeriod, a_flight.phase);
			const float _wobblePitch = _wobbleRad * std::sin(_wobbleArg);
			const float _wobbleRoll  = _wobbleRad * std::cos(_wobbleArg * 0.73f);
			const float _wobbleYaw   = _wobbleRad * 0.6f * std::sin(_wobbleArg * 0.41f);

			a_trs.quat = Math::Quaternion::CreateFromYawPitchRoll(
				a_flight.yaw + _wobbleYaw, a_flight.pitch + _wobblePitch, a_flight.roll + _wobbleRoll);
			a_trs.isDirty = true;
		}
	}

	void DroneFlightSystem::Init(Engine::ECS::World& a_world)
	{
		a_world.ActiveTask<const Component::TargetEntityComponent, Component::DroneFlightComponent, Component::LocalTransformComponent,
			Component::MoveIntentComponent, Component::DesiredVelocityComponent>(
			Engine::ECS::ESystemPhase::Update,
			"DroneFlightSystem",
			[](
				Engine::ECS::Chunk*               a_pChunk,
				uint32_t                          a_count,
				const Engine::ECS::SystemContext& a_ctx,
				std::span<const Component::TargetEntityComponent>      a_targetArray,
				std::span<Component::DroneFlightComponent>             a_flightArray,
				std::span<Component::LocalTransformComponent>          a_trsArray,
				std::span<Component::MoveIntentComponent>              a_moveArray,
				std::span<Component::DesiredVelocityComponent>         a_velArray
			)
			{
				auto& _world = *a_ctx.pWorld;
				const float _dt = a_ctx.dt;

				const auto& _physics = _world.GetResource<Engine::Physics::PhysicsWorld>();

				const WorldResource::BoundaryResource* _pBoundary = nullptr;
				if (_world.HasResource<WorldResource::BoundaryResource>())
				{
					const auto& _boundary = _world.GetResource<WorldResource::BoundaryResource>();
					if (_boundary.isActive) _pBoundary = &_boundary;
				}

				for (size_t _i = 0; _i < a_count; ++_i)
				{
					const Component::TargetEntityComponent& _target = a_targetArray[_i];
					Component::DroneFlightComponent&        _flight = a_flightArray[_i];
					Component::LocalTransformComponent&     _trs    = a_trsArray[_i];
					Component::MoveIntentComponent&         _move   = a_moveArray[_i];
					Component::DesiredVelocityComponent&    _vel    = a_velArray[_i];

					const Engine::ECS::Entity _self = a_pChunk->entityData[_i];
					if (Component::IsDeadEntity(_world, _self)) continue;

					if (!_flight.isStarted) StartDrone(_flight, _trs.quat);

					const Math::Vector3 _pos = _trs.pos;
					UpdateGround(_physics, _flight, _pos, _vel.value, _self, _dt);

					//----------------------------------------------------------
					// 相手の位置
					//----------------------------------------------------------
					Math::Vector3 _targetPos = {};
					const bool _hasTarget = FindTargetPos(_world, _target, _targetPos);


					//----------------------------------------------------------
					// 高さと周回の向きを選び直す
					//----------------------------------------------------------
					UpdateFlightTimers(_flight, _dt);

					UpdateMoveIntent(_world, _self, _flight, _pos, _hasTarget, _targetPos, _move);

					UpdateVertical(_pBoundary, _pos, _hasTarget, _targetPos, _dt, _flight, _trs, _vel);

					UpdateAttitude(_vel, _pos, _hasTarget, _targetPos, _dt, _flight, _trs);
				}
			}
		)
		// 順序 : 今フレームの移動入力を足してから、速度へ直してもらう
		.Before("EnemyMovementSystem")
		// 絞り込みに使わない読み : 死亡判定と相手の位置
		.Reads<Component::HealthComponent, Component::WorldMatrixComponent>();
	}
}
