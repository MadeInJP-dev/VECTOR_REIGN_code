#include "SimpleDeathMotionSystem.h"

#include "Engine/ECS/World/World.h"
#include "Application/WorldResource/OneShotEffectEventResource.h"

#include "Engine/ECS/Components/Lifecycle/PostDeserializeTag.h"

#include "Application/Components/Character/SimpleDeathMotionComponent.h"
#include "Application/Components/Character/DeathSmokeTag.h"
#include "Application/Components/Combat/HealthComponent.h"
#include "Application/Components/Render/ModelComponent.h"
#include "Application/Components/Transform/LocalTransformComponent.h"
#include "Engine/ECS/Components/HierarchyComponent.h"
#include "Application/Components/Effect/EffectPlayRequestComponent.h"
#include "Application/Components/Movement/DesiredVelocityComponent.h"
#include "Application/Components/Physics/ColliderComponent.h"
#include "Application/Utility/EffectSpawnHelper.h"

#include "Engine/Physics/PhysicsWorld.h"

namespace App::System
{
	//==============================================================================
	// SimpleDeathMotionSystem
	//
	// SimpleDeathMotionComponent を持つキャラクターが死んだら(HealthComponent.isDead)、
	//
	//   Alive   → 死んだ瞬間に爆発を積み、爆風でランダムな水平の向きへ押し出し、煙を子として出して Falling へ
	//   Falling → 黒くしながら回して落とす。進む向きへレイを打ち、地面についたら爆発(地面用があればそちら)を積んで Landed へ
	//   Landed  → 着地した位置と向きに留め、destroyTime たったら解放予約(isDestroyFade なら縮めながら)
	//
	// ・爆発は OneShotEffectEventResource へ積むだけ。出すのは OneShotEffectSystem。
	// ・煙は落下中ずっと付いて来てほしいので、単発エフェクトではなく子のエフェクトとして出す
	//   (DeathSmokeTag)。止めるのは煙の側(DeathSmokeSystem)が親の段を見て行う。
	// ・落とすのは Physics 帯の移動の後。死んでいるあいだ移動入力は DeathStateSystem が消すので、
	//   落ち始めてからの位置はここが自分で持ち、毎フレーム書き込む(SimpleDeathMotionComponent.motionPos)。
	//   移動系や当たり判定(プレイヤーの接地の吸着など)が動かした分は捨て、押し出しと落下だけで動かす。
	//   重力を持つもの(プレイヤー)は目標速度の上下も消しておく(溜まり続けて着地の判定などに出ないように)。
	// ・重力はシーンの設定(ScenePhysics)。PhysicsWorld::GetGravity で引く。
	//   重力が 0 のシーンでは地面につかないので、maxFallTime でその場に着地した扱いになる。
	// ・位置は LocalTransform をワールドとして扱う(親を持たないキャラクター前提)。
	// ・HealthComponent の releaseDelay では消えない(DeathReleaseSystem が除外している)。
	//==============================================================================
	namespace
	{
		// 重力の逆向きとの内積がこれ以上の面を地面として扱う(これより寝ている面は壁)
		constexpr float GROUND_NORMAL_DOT = 0.3f;

		// rotStrength = 1 のときの回転の速さ(度/秒)
		constexpr float BASE_SPIN_DEG = 180.0f;

		// 回転の速さを個体ごとにばらす幅(±)
		constexpr float SPIN_JITTER = 0.25f;

		// 落下中の煙を同時に出す数の上限(ボスの爆散で千体が一気に落ちても重くならないように)
		constexpr uint32_t MAX_DEATH_SMOKE = 48;

		// 向きがそろわない回転軸(単位ベクトル)
		Math::Vector3 RandomAxis()
		{
			Math::Vector3 _axis(
				Math::Random::Float(-1.0f, 1.0f),
				Math::Random::Float(-1.0f, 1.0f),
				Math::Random::Float(-1.0f, 1.0f));
			if (_axis.LengthSquared() < 1e-6f) _axis = Math::Vector3(1.0f, 0.0f, 0.0f);
			_axis.Normalize();
			return _axis;
		}

		// 爆風の初速 : ランダムな水平(上の向きに垂直な面)の向きへ押し出し、上へも少し足す
		Math::Vector3 BlastVelocity(const Component::SimpleDeathMotionComponent& a_motion, const Math::Vector3& a_upDir)
		{
			// 重力が 0 のシーンでは上が決まらないので、Y を上とみなす
			const Math::Vector3 _up = (a_upDir.LengthSquared() > 1e-8f) ? a_upDir : Math::Vector3(0.0f, 1.0f, 0.0f);

			Math::Vector3 _velocity = _up * a_motion.blastUpSpeed;
			if (a_motion.blastSpeed <= 0.0f) return _velocity;

			// 上に垂直な面へ落としたランダムな向き(たまたま上と平行なら引き直す)
			Math::Vector3 _dir = {};
			for (int _attempt = 0; _attempt < 4; ++_attempt)
			{
				_dir = RandomAxis();
				_dir -= _up * _dir.Dot(_up);
				if (_dir.LengthSquared() > 1e-4f) break;
			}
			if (_dir.LengthSquared() <= 1e-4f) return _velocity;
			_dir.Normalize();

			const float _jitter = std::clamp(a_motion.blastSpeedJitter, 0.0f, 1.0f);
			_velocity += _dir * (a_motion.blastSpeed * Math::Random::Float(1.0f - _jitter, 1.0f + _jitter));
			return _velocity;
		}

		// 爆発を積む(出すのは OneShotEffectSystem)
		void PushExplosion(Engine::ECS::World& a_world, const Core::GUID& a_guid, float a_scale, const Math::Vector3& a_pos)
		{
			if (a_guid == Core::DEFAULT_GUID) return;

			WorldResource::OneShotEffectEvent _event = {};
			_event.effectGUID = a_guid;
			_event.worldMat = Math::Matrix::CreateTranslation(a_pos);
			_event.scale = a_scale;

			a_world.RefResource<WorldResource::OneShotEffectEventResource>().Push(_event);
		}

		// 黒くする : 0 で元の色、1 で真っ黒(アルファと発光の色はそのまま)
		void ApplyBlacken(Component::ModelComponent& a_model, const Component::SimpleDeathMotionComponent& a_motion, float a_rate)
		{
			const float _keep = 1.0f - std::clamp(a_rate, 0.0f, 1.0f);

			a_model.colorScale.r = a_motion.baseColor.r * _keep;
			a_model.colorScale.g = a_motion.baseColor.g * _keep;
			a_model.colorScale.b = a_motion.baseColor.b * _keep;
			a_model.emissiveIntensity = a_motion.baseEmissiveIntensity * _keep;
		}

		// 死んだ瞬間 : 爆発して落ち始める
		void BeginFalling(
			Engine::ECS::World& a_world,
			Engine::ECS::Entity a_self,
			Component::SimpleDeathMotionComponent& a_motion,
			const Component::LocalTransformComponent& a_trans,
			const Component::ModelComponent& a_model,
			const Math::Vector3& a_upDir)
		{
			a_motion.phase = Component::ESimpleDeathMotionPhase::Falling;
			a_motion.timer = 0.0f;
			a_motion.rotation = a_trans.quat;
			a_motion.motionPos = a_trans.pos;

			// 爆風で押し出す
			a_motion.velocity = BlastVelocity(a_motion, a_upDir);

			// 回転は軸をランダムに、速さは個体ごとに少しばらす
			a_motion.spinAxis = RandomAxis();
			a_motion.spinSpeedDeg = BASE_SPIN_DEG * a_motion.rotStrength
				* Math::Random::Float(1.0f - SPIN_JITTER, 1.0f + SPIN_JITTER);

			// 黒くする・縮める前の見た目を覚えておく
			a_motion.baseColor = a_model.colorScale;
			a_motion.baseEmissiveIntensity = a_model.emissiveIntensity;
			a_motion.baseScale = a_trans.scale;

			PushExplosion(a_world, a_motion.explosionGUID, a_motion.explosionScale, a_trans.pos);

			// 煙は子として出す(位置だけ付いて行く)。止めるのは DeathSmokeSystem。
			// 千体が一気に落ちても重くならないよう、同時に出す数には上限がある
			auto& _events = a_world.RefResource<WorldResource::OneShotEffectEventResource>();
			a_motion.hasSmoke = false;
			if (a_motion.smokeGUID != Core::DEFAULT_GUID && _events.activeDeathSmoke < MAX_DEATH_SMOKE)
			{
				a_motion.hasSmoke = true;
				++_events.activeDeathSmoke;
				App::Utility::ReserveSpawnChildEffect(
					a_world, a_motion.smokeGUID, a_self, a_motion.smokeScale,
					{ a_world.GetCompTypeID<Component::DeathSmokeTag>() });
			}
		}

		// 地面についた : もう一度爆発して止まる。止まる位置は今の本体の位置
		void Land(
			Engine::ECS::World& a_world,
			Component::SimpleDeathMotionComponent& a_motion,
			Component::ModelComponent& a_model,
			const Component::LocalTransformComponent& a_trans,
			const Math::Vector3& a_explosionPos)
		{
			a_motion.phase = Component::ESimpleDeathMotionPhase::Landed;
			a_motion.timer = 0.0f;
			a_motion.velocity = Math::Vector3(0.0f, 0.0f, 0.0f);
			a_motion.motionPos = a_trans.pos;

			// 煙は落ちているあいだだけ。枠を返す
			if (a_motion.hasSmoke)
			{
				a_motion.hasSmoke = false;
				auto& _events = a_world.RefResource<WorldResource::OneShotEffectEventResource>();
				if (_events.activeDeathSmoke > 0) --_events.activeDeathSmoke;
			}

			// 黒くなりきる前に落ちきっても、着地した時点で真っ黒にする
			ApplyBlacken(a_model, a_motion, 1.0f);

			// 地面用の爆発があればそれ、無ければ空中と同じ爆発
			if (a_motion.landExplosionGUID != Core::DEFAULT_GUID)
			{
				PushExplosion(a_world, a_motion.landExplosionGUID, a_motion.landExplosionScale, a_explosionPos);
			}
			else
			{
				PushExplosion(a_world, a_motion.explosionGUID, a_motion.explosionScale, a_explosionPos);
			}
		}

		/// <summary>
		/// 落ちている間 : 黒くしながら回して落とし、地面についたら止める
		/// </summary>
		void UpdateFalling(
			Engine::ECS::World& a_world,
			const Engine::Physics::PhysicsWorld& a_physicsWorld,
			Engine::ECS::Entity a_self,
			uint32_t a_queryMask,
			const Math::Vector3& a_gravity,
			const Math::Vector3& a_upDir,
			float a_dt,
			Component::SimpleDeathMotionComponent& a_motion,
			Component::LocalTransformComponent& a_trans,
			Component::ModelComponent& a_model)
		{
			a_motion.timer += a_dt;

			const float _blackenRate = (a_motion.blackenTime > 0.0f) ? (a_motion.timer / a_motion.blackenTime) : 1.0f;
			ApplyBlacken(a_model, a_motion, _blackenRate);

			// 回る : 自分で持っている向きを回して書き込む(向きを書き戻す側に上書きされない)
			if (a_motion.spinSpeedDeg != 0.0f)
			{
				const Math::Quaternion _spin = Math::Quaternion::CreateFromAxisAngle(
					a_motion.spinAxis, DirectX::XMConvertToRadians(a_motion.spinSpeedDeg) * a_dt);
				a_motion.rotation = _spin * a_motion.rotation;
				a_motion.rotation.Normalize();
			}
			a_trans.quat = a_motion.rotation;

			// 位置も自分で持っているものから進める(移動系・当たり判定が動かした分は捨てる)
			a_trans.pos = a_motion.motionPos;
			a_trans.isDirty = true;

			// 落ちる : 進む向きへ「進む量 + 接地面までの距離」のレイを打つ
			a_motion.velocity += a_gravity * a_motion.gravityScale * a_dt;
			const Math::Vector3 _move = a_motion.velocity * a_dt;
			const float _moveLen = _move.Length();

			bool _isBlocked = false;
			if (_moveLen > 1e-5f)
			{
				Math::Ray _ray;
				_ray.origin      = a_trans.pos;
				_ray.direction   = _move / _moveLen;
				_ray.maxDistance = _moveLen + a_motion.groundOffset;

				Engine::Physics::RayHit _hit = {};
				if (a_physicsWorld.CastRay(_ray, a_queryMask, a_self, _hit) && a_motion.velocity.Dot(_hit.normal) < 0.0f)
				{
					// 重力に向かい合う面なら地面。そこで止める
					if (_hit.normal.Dot(a_upDir) >= GROUND_NORMAL_DOT)
					{
						a_trans.pos = _hit.position + _hit.normal * a_motion.groundOffset;
						a_trans.isDirty = true;
						Land(a_world, a_motion, a_model, a_trans, _hit.position);
						return;
					}

					// 壁は抜けないよう、面に向かう速さだけ捨ててこのフレームは動かない
					a_motion.velocity -= _hit.normal * a_motion.velocity.Dot(_hit.normal);
					_isBlocked = true;
				}
			}

			if (!_isBlocked)
			{
				a_trans.pos += _move;
			}
			a_motion.motionPos = a_trans.pos;

			// 地面が見つからないまま時間が過ぎたら、その場で着地した扱いにする
			if (a_motion.maxFallTime > 0.0f && a_motion.timer >= a_motion.maxFallTime)
			{
				Land(a_world, a_motion, a_model, a_trans, a_trans.pos);
			}
		}

		/// <summary>
		/// 地面についた後 : 着地した位置と向きに留め、時間で消える
		/// </summary>
		void UpdateLanded(
			Engine::ECS::World& a_world,
			Engine::ECS::Entity a_self,
			float a_dt,
			Component::SimpleDeathMotionComponent& a_motion,
			Component::LocalTransformComponent& a_trans)
		{
			// 着地した位置と向きに留める(惰性や向きを書き戻す側に動かされない)
			a_trans.pos = a_motion.motionPos;
			a_trans.quat = a_motion.rotation;
			a_trans.isDirty = true;

			// マイナスは消えない
			if (a_motion.destroyTime < 0.0f) return;

			a_motion.timer += a_dt;

			// だんだん縮めて消す
			if (a_motion.isDestroyFade && a_motion.destroyTime > 0.0f)
			{
				const float _rate = std::clamp(1.0f - a_motion.timer / a_motion.destroyTime, 0.0f, 1.0f);
				a_trans.scale = a_motion.baseScale * _rate;
				a_trans.isDirty = true;
			}

			// 0 なら着地した次のフレームで消える。
			// 解放予約したものは次の BeginFrame で ActiveTag が外れるので、二度は当たらない
			if (a_motion.timer >= a_motion.destroyTime)
			{
				a_world.ReserveReleaseEntity(a_self);
			}
		}

		/// <summary>
		/// エフェクトのハンドルを取り、段を生きているところへ戻す
		/// </summary>
		void RunDeathMotionFixup(
			Engine::ECS::Chunk* /*a_pChunk*/,
			uint32_t a_count,
			const Engine::ECS::SystemContext& a_ctx,
			std::span<Component::SimpleDeathMotionComponent> a_motionArray)
		{
			auto* _pResourceManager = a_ctx.pServices->pResourceManager;
			if (!_pResourceManager) return;

			// 未設定ならハンドルを空に、設定されていれば取り直して先読みする
			auto _acquire = [&](const Core::GUID& a_guid, Engine::Handle<Engine::Resource::EffectAsset>& a_handle)
			{
				if (a_guid == Core::DEFAULT_GUID)
				{
					a_handle = {};
					return;
				}
				_pResourceManager->LoadImmediate(a_handle, a_guid);
				App::Utility::WarmupEffectParticles(*a_ctx.pServices, a_handle);
			};

			for (size_t _i = 0; _i < a_count; ++_i)
			{
				Component::SimpleDeathMotionComponent& _motion = a_motionArray[_i];

				_motion.phase = Component::ESimpleDeathMotionPhase::Alive;
				_motion.timer = 0.0f;
				_motion.velocity = Math::Vector3(0.0f, 0.0f, 0.0f);

				_acquire(_motion.explosionGUID, _motion.explosionHandle);
				_acquire(_motion.landExplosionGUID, _motion.landExplosionHandle);
				_acquire(_motion.smokeGUID, _motion.smokeHandle);
			}
		}

		/// <summary>
		/// 死んだら落とし、地面についたら止めて、時間で消す
		/// </summary>
		void RunDeathMotion(
			Engine::ECS::Chunk* a_pChunk,
			uint32_t a_count,
			const Engine::ECS::SystemContext& a_ctx,
			std::span<const Component::HealthComponent> a_healthArray,
			std::span<Component::SimpleDeathMotionComponent> a_motionArray,
			std::span<Component::LocalTransformComponent> a_transArray,
			std::span<Component::ModelComponent> a_modelArray)
		{
			auto& _world = *a_ctx.pWorld;
			if (!_world.HasResource<WorldResource::OneShotEffectEventResource>()) return;

			const auto& _physicsWorld = _world.GetResource<Engine::Physics::PhysicsWorld>();
			const uint32_t _queryMask = static_cast<uint32_t>(Component::ECollisionLayer::StaticObject);
			const float _dt = a_ctx.dt;

			// 重力はシーンの設定(ScenePhysics)が物理空間へ流し込んだもの。
			// 地面かどうかは、重力の逆向き(上)に面が向いているかで見る
			const Math::Vector3 _gravity = _physicsWorld.GetGravity();
			Math::Vector3 _upDir = -_gravity;
			if (_upDir.LengthSquared() > 1e-8f) _upDir.Normalize();

			for (size_t _i = 0; _i < a_count; ++_i)
			{
				Component::SimpleDeathMotionComponent&    _motion = a_motionArray[_i];
				Component::LocalTransformComponent& _trans  = a_transArray[_i];
				Component::ModelComponent&          _model  = a_modelArray[_i];
				const Engine::ECS::Entity _self = a_pChunk->entityData[_i];

				// 死んでからの上下はここが受け持つ。重力を持つもの(プレイヤー)の上下の目標速度を消し、
				// GravitySystem の重力と二重に落ちたり、着地後に溜まり続けたりしないようにする
				if (_motion.phase != Component::ESimpleDeathMotionPhase::Alive && _world.HasComponent<Component::DesiredVelocityComponent>(_self))
				{
					_world.RefData<Component::DesiredVelocityComponent>(_self)->value.y = 0.0f;
				}

				switch (_motion.phase)
				{
				//------------------------------------------------------
				// 生きている : 死んだら落ち始める
				//------------------------------------------------------
				case Component::ESimpleDeathMotionPhase::Alive:
				{
					if (!a_healthArray[_i].isDead) break;

					BeginFalling(_world, _self, _motion, _trans, _model, _upDir);
					if (_motion.blackenTime <= 0.0f) ApplyBlacken(_model, _motion, 1.0f);
					break;
				}

				//------------------------------------------------------
				// 落ちている : 黒くしながら回して落とす
				//------------------------------------------------------
				case Component::ESimpleDeathMotionPhase::Falling:
				{
						UpdateFalling(_world, _physicsWorld, _self, _queryMask, _gravity, _upDir, _dt, _motion, _trans, _model);
					break;
				}

				//------------------------------------------------------
				// 地面についた : 時間で消える
				//------------------------------------------------------
				case Component::ESimpleDeathMotionPhase::Landed:
				{
						UpdateLanded(_world, _self, _dt, _motion, _trans);
					break;
				}

				default:
					break;
				}
			}
		}

		/// <summary>
		/// 落下中の煙 : 親が落ちているあいだだけ出す
		/// </summary>
		void RunDeathSmoke(
			Engine::ECS::Chunk* a_pChunk,
			uint32_t a_count,
			const Engine::ECS::SystemContext& a_ctx,
			std::span<const Component::DeathSmokeTag> /*a_tagArray*/,
			std::span<const Engine::ECS::HierarchyComponent> a_hierarchyArray,
			std::span<Component::EffectPlayRequestComponent> a_requestArray)
		{
			auto& _world = *a_ctx.pWorld;

			for (size_t _i = 0; _i < a_count; ++_i)
			{
				const Engine::ECS::Entity _parent = a_hierarchyArray[_i].parentID;

				if (_parent == Engine::ECS::Limits::INVALID_ENTITY || !_world.IsAliveEntity(_parent))
				{
					a_requestArray[_i].isPlay = false;
					_world.ReserveReleaseEntity(a_pChunk->entityData[_i]);
					continue;
				}

				const auto* _pMotion = _world.HasComponent<Component::SimpleDeathMotionComponent>(_parent)
					? _world.RefData<Component::SimpleDeathMotionComponent>(_parent)
					: nullptr;

				a_requestArray[_i].isPlay = _pMotion && _pMotion->phase == Component::ESimpleDeathMotionPhase::Falling;
			}
		}
	}

	void SimpleDeathMotionSystem::Init(Engine::ECS::World& a_world)
	{
		//--------------------------------------------------------------------------
		// [PostDeserialize] エフェクトのハンドルを取り、段を生きているところへ戻す
		//
		// プレハブから写した値は持ち主ではないので、必ず取り直す。
		// 死んだ瞬間に読み込みが走って最初の爆発が遅れないよう、ここで読み切って先読みもしておく
		//--------------------------------------------------------------------------
		a_world.PostDeserializeTask<Component::SimpleDeathMotionComponent>(
			"SimpleDeathMotionFixupSystem",
			RunDeathMotionFixup
		);

		//--------------------------------------------------------------------------
		// [Physics] 死んだら落とし、地面についたら止めて、時間で消す
		//
		// 爆発の積み込み・煙の生成・解放予約をするのでメインスレッドで回す
		//--------------------------------------------------------------------------
		a_world.ActiveTask<const Component::HealthComponent, Component::SimpleDeathMotionComponent, Component::LocalTransformComponent, Component::ModelComponent>(
			Engine::ECS::ESystemPhase::Physics,
			"SimpleDeathMotionSystem",
			RunDeathMotion
		)
		// 物理空間へレイを撃つ
		.ReadsResource<Engine::Physics::PhysicsWorld>()
		// 爆発を積む(出すのは OneShotEffectSystem)
		.WritesResource<WorldResource::OneShotEffectEventResource>()
		// 絞り込みに使わない書き : 死んでからは上下の目標速度を消す
		.Writes<Component::DesiredVelocityComponent>()
		// 順序 : 姿勢(LocalTransform)の書き手同士。移動と押し出しの後に落とし、闘技場の外へは境界面で押し戻す
		.After({ "MovementIntegrationSystem", "PositionIntegrationSystem", "RayCollisionSystem", "CapsuleCollisionSystem", "SphereCollisionSystem" })
		.Before("BoundaryClampSystem");

		//--------------------------------------------------------------------------
		// [Physics] 落下中の煙 : 親が落ちているあいだだけ出す
		//
		// 煙は遅延生成なので、出した側(SimpleDeathMotionSystem)は煙の ID を知らない。
		// そこで煙の側から親の段を見て、再生の要求を書く。
		// 親が居なくなっていたら(煙が出る前に親が消えた)自分も消える
		//--------------------------------------------------------------------------
		a_world.ActiveTask<const Component::DeathSmokeTag, const Engine::ECS::HierarchyComponent, Component::EffectPlayRequestComponent>(
			Engine::ECS::ESystemPhase::Physics,
			"DeathSmokeSystem",
			RunDeathSmoke
		)
		// 順序 : 親の段は SimpleDeathMotionSystem が書くので、その後で読む
		.After("SimpleDeathMotionSystem")
		// 絞り込みに使わない読み : 親の死亡モーション
		.Reads<Component::SimpleDeathMotionComponent>();
	}
}
