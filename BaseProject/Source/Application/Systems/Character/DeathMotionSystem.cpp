#include "DeathMotionSystem.h"

#include <cstring>

#include "Application/ECS/World/APPWorld.h"
#include "Application/ECS/Event/EffectEvent/EffectEvent.h"

#include "Application/Components/Core/PhaseTag/PostDeserializeTag.h"

#include "Application/Components/Character/DeathMotionComponent.h"
#include "Application/Components/Combat/HealthComponent.h"
#include "Application/Components/Effect/BallisticComponent.h"
#include "Application/Components/Movement/DesiredVelocityComponent.h"
#include "Application/Components/Transform/LocalTransformComponent.h"
#include "Application/Components/Transform/HierarchyComponent.h"
#include "Application/Utility/EffectSpawnHelper.h"
#include "Application/Utility/PrefabSpawnHelper.h"

#include "Engine/Physics/PhysicsWorld.h"

namespace App::System
{
	//==============================================================================
	// DeathMotionSystem
	//
	// DeathMotionComponent を持つキャラクターが死んだら(HealthComponent.isDead)、1 度だけ
	//
	//   爆発を積む → 部位のプレハブの材料を作る → 子を親子から切り離して飛ばす → 本体を消す
	//
	// ・プレハブのルートは生成しない。子のローカルの姿勢を、本体の姿勢を親としたワールドへ直し、
	//   親子の部品(HierarchyComponent)を外して、独立したエンティティとして遅延生成する。
	//   エンティティ同士の親子にしないので、飛んだ後は互いに影響しない。
	// ・飛んだ後は BallisticSystem に任せる。ここで書くのは初速と回転だけ。
	// ・本体は消さずに小さくする(子の武器なども親の行列で一緒に小さくなる)。
	//   カメラや音の聞き手が追っているので、リザルトへ移るまで死んだ位置に留める。
	//   残した本体の重力が溜まり続けないよう、目標速度の上下も消す。
	// ・反復中なので生成は遅延(ReserveCreateEntityWithData)。切り離すので GUID のつながりは要らない。
	//==============================================================================
	namespace
	{
		// 消すときに本体の大きさへ掛ける倍率(0 にすると行列の逆が取れなくなるものがあるので小さな値)
		constexpr float HIDDEN_SCALE_RATE = 0.001f;

		// 向きがそろわない単位ベクトル
		Math::Vector3 RandomDir()
		{
			Math::Vector3 _dir(
				Math::Random::Float(-1.0f, 1.0f),
				Math::Random::Float(-1.0f, 1.0f),
				Math::Random::Float(-1.0f, 1.0f));
			if (_dir.LengthSquared() < 1e-6f) _dir = Math::Vector3(1.0f, 0.0f, 0.0f);
			_dir.Normalize();
			return _dir;
		}

		// 爆発を積む(出すのは OneShotEffectSystem)
		void PushExplosion(Engine::ECS::World& a_world, const Core::GUID& a_guid, float a_scale, const Math::Vector3& a_pos)
		{
			if (a_guid == Core::DEFAULT_GUID) return;

			ECS::OneShotEffectEvent _event = {};
			_event.effectGUID = a_guid;
			_event.worldMat = Math::Matrix::CreateTranslation(a_pos);
			_event.scale = a_scale;

			a_world.RefResource<ECS::OneShotEffectEventResource>().Push(_event);
		}

		// 部位を切り離して飛ばす。戻り値は部位全体の中心(爆発の位置に使う)
		Math::Vector3 SpawnDebris(
			Engine::ECS::World& a_world,
			const Engine::Resource::Prefab& a_prefab,
			const Component::DeathMotionComponent& a_motion,
			const Component::LocalTransformComponent& a_trans,
			const Math::Vector3& a_upDir)
		{
			std::vector<Engine::Resource::PrefabInstanceData> _instanceVec = {};
			if (!App::Utility::BuildSpawnInstanceData(a_world, a_prefab, {}, _instanceVec)) return a_trans.pos;
			if (_instanceVec.size() < 2) return a_trans.pos;

			const auto _transTypeID     = a_world.GetCompTypeID<Component::LocalTransformComponent>();
			const auto _ballisticTypeID = a_world.GetCompTypeID<Component::BallisticComponent>();
			const auto _hierarchyTypeID = a_world.GetCompTypeID<Component::HierarchyComponent>();

			//------------------------------------------------------------------
			// 姿勢をワールドへ直す : ルートの代わりは本体。親が子より前に並んでいる
			//------------------------------------------------------------------
			std::vector<Math::Matrix> _worldVec(_instanceVec.size());
			_worldVec[0] = Math::Matrix::CreateScale(a_trans.scale)
				* Math::Matrix::CreateFromQuaternion(a_trans.quat)
				* Math::Matrix::CreateTranslation(a_trans.pos);

			Math::Vector3 _center = {};
			for (size_t _i = 1; _i < _instanceVec.size(); ++_i)
			{
				Component::LocalTransformComponent _local = {};
				if (uint8_t* _pBuf = App::Utility::EnsureInstanceComponent(a_world, _instanceVec[_i], _transTypeID))
				{
					std::memcpy(&_local, _pBuf, sizeof(_local));
				}

				const int _parent = (std::max)(_instanceVec[_i].parentIndex, 0);
				_worldVec[_i] = Math::Matrix::CreateScale(_local.scale)
					* Math::Matrix::CreateFromQuaternion(_local.quat)
					* Math::Matrix::CreateTranslation(_local.pos)
					* _worldVec[static_cast<size_t>(_parent)];
				_center += _worldVec[_i].Translation();
			}
			_center /= static_cast<float>(_instanceVec.size() - 1);

			//------------------------------------------------------------------
			// 子を切り離して、初速と回転を入れて出す
			//------------------------------------------------------------------
			const float _jitter = std::clamp(a_motion.blastSpeedJitter, 0.0f, 1.0f);
			const float _spinMin = (std::min)(a_motion.spinMinDeg, a_motion.spinMaxDeg);
			const float _spinMax = (std::max)(a_motion.spinMinDeg, a_motion.spinMaxDeg);

			for (size_t _i = 1; _i < _instanceVec.size(); ++_i)
			{
				Engine::Resource::PrefabInstanceData& _data = _instanceVec[_i];

				// 親子を外す
				_data.sig.reset(_hierarchyTypeID);
				_data.dataMap.erase(_hierarchyTypeID);

				// ローカルだった姿勢をワールドの値にする
				Math::Vector3 _pos = {};
				Math::Vector3 _scale = {};
				Math::Quaternion _quat = {};
				_worldVec[_i].Decompose(_scale, _quat, _pos);
				if (uint8_t* _pBuf = App::Utility::EnsureInstanceComponent(a_world, _data, _transTypeID))
				{
					Component::LocalTransformComponent _local = {};
					std::memcpy(&_local, _pBuf, sizeof(_local));
					_local.pos     = _pos;
					_local.quat    = _quat;
					_local.scale   = _scale;
					_local.isDirty = true;
					std::memcpy(_pBuf, &_local, sizeof(_local));
				}

				// 向き = 中心から部位へ + ランダム。真ん中の部位はほぼランダムになる
				Math::Vector3 _outDir = _pos - _center;
				if (_outDir.LengthSquared() > 1e-6f) _outDir.Normalize();
				Math::Vector3 _dir = _outDir + RandomDir() * a_motion.blastRandom;
				if (_dir.LengthSquared() < 1e-6f) _dir = RandomDir();
				_dir.Normalize();

				if (uint8_t* _pBuf = App::Utility::EnsureInstanceComponent(a_world, _data, _ballisticTypeID))
				{
					Component::BallisticComponent _ballistic = {};
					std::memcpy(&_ballistic, _pBuf, sizeof(_ballistic));
					_ballistic.velocity = _dir * (a_motion.blastSpeed * Math::Random::Float(1.0f - _jitter, 1.0f + _jitter))
						+ a_upDir * a_motion.blastUpSpeed;
					_ballistic.spinAxis     = RandomDir();
					_ballistic.spinSpeedDeg = Math::Random::Float(_spinMin, _spinMax);
					std::memcpy(_pBuf, &_ballistic, sizeof(_ballistic));
				}

				a_world.ReserveCreateEntityWithData(_data.sig, std::move(_data.dataMap));
			}
			return _center;
		}
	}

	void DeathMotionSystem::Init(App::ECS::APPWorld& a_world)
	{
		//--------------------------------------------------------------------------
		// [PostDeserialize] プレハブとエフェクトのハンドルを取り、生きている状態へ戻す
		//
		// プレハブから写した値は持ち主ではないので、必ず取り直す。
		// 死んだ瞬間に読み込みが走らないよう、ここで読み切って先読みもしておく
		//--------------------------------------------------------------------------
		a_world.PostDeserializeTask<Component::DeathMotionComponent>(
			Engine::ECS::ESystemType::PostDeserialize,
			"DeathMotionFixupSystem",
			[](
				Engine::ECS::Chunk*               /*a_pChunk*/,
				uint32_t                          a_count,
				const Engine::ECS::SystemContext& a_ctx,
				Component::PostDeserializeTag*               /*a_tag*/,
				Component::DeathMotionComponent*             a_motionArray
			)
			{
				auto* _pResourceManager = a_ctx.pServices->pResourceManager;
				if (!_pResourceManager) return;

				for (size_t _i = 0; _i < a_count; ++_i)
				{
					Component::DeathMotionComponent& _motion = a_motionArray[_i];
					_motion.isDone = false;

					if (_motion.debrisGUID == Core::DEFAULT_GUID) _motion.debrisHandle = {};
					else _pResourceManager->AcquireImmediate(_motion.debrisHandle, _motion.debrisGUID);

					if (_motion.explosionGUID == Core::DEFAULT_GUID)
					{
						_motion.explosionHandle = {};
					}
					else
					{
						_pResourceManager->AcquireImmediate(_motion.explosionHandle, _motion.explosionGUID);
						App::Utility::WarmupEffectParticles(*a_ctx.pServices, _motion.explosionHandle);
					}
				}
			}
		);

		//--------------------------------------------------------------------------
		// [Physics] 死んだら吹き飛ばし、残った本体を消して留める
		//
		// 爆発の積み込み・生成の予約をするのでメインスレッドで回す
		//--------------------------------------------------------------------------
		a_world.ActiveTask<const Component::HealthComponent, Component::DeathMotionComponent, Component::LocalTransformComponent>(
			Engine::ECS::ESystemType::Physics,
			"DeathMotionSystem",
			[](
				Engine::ECS::Chunk*               a_pChunk,
				uint32_t                          a_count,
				const Engine::ECS::SystemContext& a_ctx,
				Component::ActiveTag*                        /*a_tags*/,
				const Component::HealthComponent*            a_healthArray,
				Component::DeathMotionComponent*             a_motionArray,
				Component::LocalTransformComponent*          a_transArray
			)
			{
				auto& _world = *a_ctx.pWorld;
				if (!_world.HasResource<ECS::OneShotEffectEventResource>()) return;

				auto* _pResourceManager = a_ctx.pServices->pResourceManager;
				if (!_pResourceManager) return;

				// 上は重力の逆向き。重力が 0 のシーンでは Y を上とみなす
				Math::Vector3 _upDir = -_world.GetResource<Engine::Physics::PhysicsWorld>().GetGravity();
				if (_upDir.LengthSquared() > 1e-8f) _upDir.Normalize();
				else _upDir = Math::Vector3(0.0f, 1.0f, 0.0f);

				for (size_t _i = 0; _i < a_count; ++_i)
				{
					Component::DeathMotionComponent&    _motion = a_motionArray[_i];
					Component::LocalTransformComponent& _trans  = a_transArray[_i];
					const Engine::ECS::Entity _self = a_pChunk->entityData[_i];

					if (!a_healthArray[_i].isDead) continue;

					//------------------------------------------------------
					// 死んだ瞬間 : 爆発して、部位を飛ばして、本体を消す
					//------------------------------------------------------
					if (!_motion.isDone)
					{
						_motion.isDone      = true;
						_motion.deathPos    = _trans.pos;
						_motion.hiddenScale = _trans.scale * HIDDEN_SCALE_RATE;

						Math::Vector3 _center = _trans.pos;
						if (const auto* _pPrefab = _pResourceManager->Get(_motion.debrisHandle))
						{
							_center = SpawnDebris(_world, *_pPrefab, _motion, _trans, _upDir);
						}
						PushExplosion(_world, _motion.explosionGUID, _motion.explosionScale, _center);
					}

					//------------------------------------------------------
					// 残った本体 : 見えないまま死んだ位置に留める
					// (移動系・当たり判定が動かした分は捨てる)
					//------------------------------------------------------
					_trans.pos     = _motion.deathPos;
					_trans.scale   = _motion.hiddenScale;
					_trans.isDirty = true;

					if (_world.HasComponent<Component::DesiredVelocityComponent>(_self))
					{
						_world.RefData<Component::DesiredVelocityComponent>(_self)->value.y = 0.0f;
					}
				}
			}
		)
		// 物理空間の重力を読む
		.ReadsResource<Engine::Physics::PhysicsWorld>()
		// 爆発を積む(出すのは OneShotEffectSystem)
		.WritesResource<ECS::OneShotEffectEventResource>()
		// 絞り込みに使わない書き : 残った本体の上下の目標速度を消す
		.Writes<Component::DesiredVelocityComponent>()
		// 順序 : 姿勢(LocalTransform)の書き手同士。移動と押し出しの後に留め、闘技場の外へは境界面で押し戻す
		.After({ "MovementIntegrationSystem", "PositionIntegrationSystem", "RayCollisionSystem", "CapsuleCollisionSystem", "SphereCollisionSystem" })
		.Before("BoundaryClampSystem");
	}
}
