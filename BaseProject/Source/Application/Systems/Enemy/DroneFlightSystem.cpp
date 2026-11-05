#include "DroneFlightSystem.h"

#include "Application/ECS/World/APPWorld.h"

#include "Application/Components/Enemy/DroneFlightComponent.h"
#include "Application/Components/Combat/TargetEntityComponent.h"
#include "Application/Components/Combat/HealthComponent.h"
#include "Application/Components/Movement/DesiredVelocityComponent.h"
#include "Application/Components/Movement/MoveIntentComponent.h"
#include "Application/Components/Physics/Collider.h"
#include "Application/Components/Transform/LocalTransformComponent.h"
#include "Application/Components/Transform/WorldMatrixComponent.h"
#include "Application/InstanceResource/BoundaryResource.h"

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
	}

	void DroneFlightSystem::Init(App::ECS::APPWorld& a_world)
	{
		a_world.ActiveTask<const Component::TargetEntityComponent, Component::DroneFlightComponent, Component::LocalTransformComponent,
			Component::MoveIntentComponent, Component::DesiredVelocityComponent>(
			Engine::ECS::ESystemType::Update,
			"DroneFlightSystem",
			[](
				Engine::ECS::Chunk*               a_pChunk,
				uint32_t                          a_count,
				const Engine::ECS::SystemContext& a_ctx,
				Component::ActiveTag*                        /*a_tags*/,
				const Component::TargetEntityComponent*      a_targetArray,
				Component::DroneFlightComponent*             a_flightArray,
				Component::LocalTransformComponent*          a_trsArray,
				Component::MoveIntentComponent*              a_moveArray,
				Component::DesiredVelocityComponent*         a_velArray
			)
			{
				auto& _world = *a_ctx.pWorld;
				const float _dt = a_ctx.dt;

				const auto& _physics = _world.GetResource<Engine::Physics::PhysicsWorld>();

				const InstanceResource::BoundaryResource* _pBoundary = nullptr;
				if (_world.HasResource<InstanceResource::BoundaryResource>())
				{
					const auto& _boundary = _world.GetResource<InstanceResource::BoundaryResource>();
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
					bool          _hasTarget = false;
					Math::Vector3 _targetPos = {};
					if (_target.isFind && _target.targetEntity != Engine::ECS::Limits::INVALID_ENTITY &&
						_world.HasComponent<Component::WorldMatrixComponent>(_target.targetEntity))
					{
						if (const auto* _pWorldMat = _world.RefData<Component::WorldMatrixComponent>(_target.targetEntity))
						{
							_targetPos = Math::Matrix(_pWorldMat->worldMat).Translation();
							_hasTarget = true;
						}
					}

					//----------------------------------------------------------
					// 高さと周回の向きを選び直す
					//----------------------------------------------------------
					_flight.time += _dt;

					if (_flight.heightInterval > 0.0f)
					{
						_flight.heightTimer -= _dt;
						if (_flight.heightTimer <= 0.0f)
						{
							_flight.heightTimer = _flight.heightInterval;
							_flight.height = Math::Random::Float(_flight.heightMin, _flight.heightMax);
						}
					}

					_flight.orbitTimer -= _dt;
					if (_flight.orbitTimer <= 0.0f)
					{
						_flight.orbitTimer = Math::Random::Float(_flight.orbitFlipMin, _flight.orbitFlipMax);
						_flight.orbitSign = -_flight.orbitSign;
					}

					//----------------------------------------------------------
					// 左右 : 周回と味方との間隔を移動入力へ足す
					//----------------------------------------------------------
					Math::Vector3 _intent = { _move.value.x, 0.0f, _move.value.z };

					if (_hasTarget)
					{
						Math::Vector3 _to = _targetPos - _pos;
						_to.y = 0.0f;

						const float _toLenSq = _to.LengthSquared();
						if (_toLenSq > 1e-6f)
						{
							// 左手系 +Z 前方なので、上 × 前 が右になる
							const Math::Vector3 _side = Math::Vector3(0.0f, 1.0f, 0.0f).Cross(_to / std::sqrt(_toLenSq));
							const float _scale = (_intent.LengthSquared() < STOPPED_INTENT * STOPPED_INTENT) ? 1.0f : MOVING_ORBIT_SCALE;
							_intent += _side * (_flight.orbitSign * _flight.orbitThrottle * _scale);
						}
					}

					if (_flight.separationRadius > 0.0f)
					{
						Math::Vector3 _away = {};
						_world.ForEach<const Component::DroneFlightComponent, const Component::LocalTransformComponent>(
							[&](Engine::ECS::Chunk* a_pOther, uint32_t a_otherCount,
								const Component::DroneFlightComponent* /*a_otherFlight*/,
								const Component::LocalTransformComponent* a_otherTrs)
							{
								for (uint32_t _o = 0; _o < a_otherCount; ++_o)
								{
									if (a_pOther->entityData[_o] == _self) continue;

									Math::Vector3 _diff = _pos - Math::Vector3(a_otherTrs[_o].pos);
									_diff.y = 0.0f;

									const float _distSq = _diff.LengthSquared();
									const float _radius = _flight.separationRadius;
									if (_distSq >= _radius * _radius || _distSq <= 1e-6f) continue;

									// 近いほど強く離れる
									const float _dist = std::sqrt(_distSq);
									_away += (_diff / _dist) * (1.0f - _dist / _radius);
								}
							});
						_intent += _away * _flight.separationThrottle;
					}

					// 足した結果が 1 を超えたら向きだけ残す
					const float _intentLenSq = _intent.LengthSquared();
					if (_intentLenSq > 1.0f) _intent /= std::sqrt(_intentLenSq);

					_move.value.x = _intent.x;
					_move.value.z = _intent.z;

					//----------------------------------------------------------
					// 上下 : 目標の高さへ。地面より下へは行かない
					//----------------------------------------------------------
					const float _groundLimit = _flight.hasGround ? (_flight.groundY + _flight.groundClearance) : _pos.y;

					float _goalY = _hasTarget
						? (_targetPos.y + _flight.height)
						: (_groundLimit + (std::max)(_flight.height, 0.0f));
					_goalY = (std::max)(_goalY, _groundLimit);
					_goalY += _flight.bobAmplitude * std::sin(WavePhase(_flight.time, _flight.bobPeriod, _flight.phase));

					if (_pBoundary)
					{
						_goalY = _pBoundary->ClampInside({ _pos.x, _goalY, _pos.z }).y;
					}

					const float _wantSpeed = std::clamp((_goalY - _pos.y) * CLIMB_GAIN, -_flight.climbSpeed, _flight.climbSpeed);
					const float _speedDiff = _wantSpeed - _flight.verticalSpeed;
					const float _speedStep = _flight.climbAccel * _dt;
					_flight.verticalSpeed += std::clamp(_speedDiff, -_speedStep, _speedStep);
					_vel.value.y = _flight.verticalSpeed;

					// 範囲の外へ出ない(下がっている最中に壁へ当たったときなど)
					if (_pBoundary)
					{
						const Math::Vector3 _clamped = _pBoundary->ClampInside(_pos);
						if (_clamped.x != _pos.x || _clamped.z != _pos.z)
						{
							_trs.pos.x = _clamped.x;
							_trs.pos.z = _clamped.z;
							_trs.isDirty = true;
						}
					}

					//----------------------------------------------------------
					// 姿勢
					//----------------------------------------------------------
					// 向き : 相手(居なければ動いている向き)
					Math::Vector3 _faceDir = _hasTarget ? (_targetPos - _pos) : Math::Vector3(_vel.value.x, 0.0f, _vel.value.z);
					const float _horizontalLen = std::sqrt(_faceDir.x * _faceDir.x + _faceDir.z * _faceDir.z);

					if (_horizontalLen > 1e-3f)
					{
						const float _goalYaw = std::atan2(_faceDir.x, _faceDir.z);
						_flight.yaw += AngleDelta(_flight.yaw, _goalYaw) * (std::min)(TURN_RATE * _dt, 1.0f);
					}

					// 動く向きへ傾ける : 前へ進むと機首が下がり、横へ動くとそちらの側が下がる
					const float _sinYaw = std::sin(_flight.yaw);
					const float _cosYaw = std::cos(_flight.yaw);
					const float _forwardSpeed = _vel.value.x * _sinYaw + _vel.value.z * _cosYaw;
					const float _rightSpeed   = _vel.value.x * _cosYaw - _vel.value.z * _sinYaw;

					const float _maxTilt = DirectX::XMConvertToRadians(_flight.maxTiltDeg);
					const float _tiltRad = DirectX::XMConvertToRadians(_flight.tiltPerSpeed);

					const float _leanPitch = std::clamp(_forwardSpeed * _tiltRad, -_maxTilt, _maxTilt);
					const float _leanRoll  = std::clamp(-_rightSpeed * _tiltRad, -_maxTilt, _maxTilt);

					// 機首を相手へ : 正のピッチで機首が下がる
					const float _aimPitch = _hasTarget ? (-std::atan2(_faceDir.y, _horizontalLen) * _flight.pitchToTarget) : 0.0f;

					const float _rate = (std::min)(_flight.attitudeRate * _dt, 1.0f);
					_flight.pitch += (_aimPitch + _leanPitch - _flight.pitch) * _rate;
					_flight.roll  += (_leanRoll - _flight.roll) * _rate;

					// 揺れは寄せた値へ上から足す(寄せると弱まるので)
					const float _wobbleRad = DirectX::XMConvertToRadians(_flight.wobbleDeg);
					const float _wobbleArg = WavePhase(_flight.time, _flight.wobblePeriod, _flight.phase);
					const float _wobblePitch = _wobbleRad * std::sin(_wobbleArg);
					const float _wobbleRoll  = _wobbleRad * std::cos(_wobbleArg * 0.73f);
					const float _wobbleYaw   = _wobbleRad * 0.6f * std::sin(_wobbleArg * 0.41f);

					_trs.quat = Math::Quaternion::CreateFromYawPitchRoll(
						_flight.yaw + _wobbleYaw, _flight.pitch + _wobblePitch, _flight.roll + _wobbleRoll);
					_trs.isDirty = true;
				}
			}
		)
		// 順序 : 今フレームの移動入力を足してから、速度へ直してもらう
		.Before("EnemyMovementSystem")
		// 絞り込みに使わない読み : 死亡判定と相手の位置
		.Reads<Component::HealthComponent, Component::WorldMatrixComponent>();
	}
}
