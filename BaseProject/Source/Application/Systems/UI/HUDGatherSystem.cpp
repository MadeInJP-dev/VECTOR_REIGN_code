#include "HUDGatherSystem.h"

#include "Engine/ECS/World/World.h"

#include "Application/Components/Input/PlayerControlTag.h"
#include "Application/Components/Combat/HealthComponent.h"
#include "Application/Components/Combat/LockOnTargetComponent.h"
#include "Application/Components/Weapon/Shoulder/MissileLockComponent.h"
#include "Application/Components/Weapon/WeaponConfig/WeaponOverHeatComponent.h"
#include "Application/Components/Weapon/WeaponConfig/WeaponReloadComponent.h"
#include "Application/Components/Movement/BoostParamsComponent.h"
#include "Application/Components/Movement/BoostStateComponent.h"
#include "Application/Components/Movement/ChargeDashComponent.h"
#include "Application/Components/Attachment/AttachmentSlotsComponent.h"
#include "Application/Components/Weapon/Shoulder/MissileFireComponent.h"
#include "Application/Components/Movement/ActualVelocityComponent.h"
#include "Application/Components/Movement/MovementParamsComponent.h"
#include "Application/Components/Physics/GroundStateComponent.h"
#include "Application/Components/Transform/WorldMatrixComponent.h"
#include "Application/Components/Physics/ColliderComponent.h"

#include "Engine/Physics/PhysicsWorld.h"

#include "Application/WorldResource/HitEventResource.h"
#include "Application/WorldResource/PlayerHUDResource.h"

namespace App::System
{
	namespace
	{
		// 高度を測るレイの長さ(m)。これより高いと地面が無いのと同じ扱い(最大のまま出す)
		constexpr float ALTITUDE_RAY_MAX = 500.0f;

		// レイの始点を足元からこれだけ上げる(m)。足元から打つと、立っているときは地表と重なって当たらない
		constexpr float ALTITUDE_RAY_START_UP = 1.0f;

		// m/s → km/h
		constexpr float MPS_TO_KMPH = 3.6f;

		//==================================================================================
		// 操作している機体の高度と速さ
		//----------------------------------------------------------------------------------
		// 高度は真下の地面(StaticObject)までの距離。海抜ではなく対地高度にしてあるのは、
		// 起伏のある地形で「あとどれだけで着地するか」が分かる方が操作に効くため。
		//
		// 速さは実速度の大きさを km/h で出す。最大は目安の最高速(チャージダッシュがあればその速さ、
		// 無ければ移動速度)。ゲージの見え方(何で満タンか)を変えたいときは BattleHUD の ApplyGauge で上書きする。
		// 接地中は上下の成分を見ない(地面へ押し付ける下向きの速度が残っていて、止まっていても数字が出るため)
		//==================================================================================
		void GatherFlight(
			Engine::ECS::World* a_pWorld,
			Engine::ECS::Entity a_player,
			WorldResource::PlayerHUDResource& a_hud)
		{
			using WorldResource::EHUDGaugeKind;
			using WorldResource::EHUDSubject;

			if (a_pWorld->HasComponent<Component::ActualVelocityComponent>(a_player))
			{
				if (const auto* _pVel = a_pWorld->RefData<Component::ActualVelocityComponent>(a_player))
				{
					float _maxSpeed = 0.0f;
					if (a_pWorld->HasComponent<Component::ChargeDashComponent>(a_player))
					{
						if (const auto* _pDash = a_pWorld->RefData<Component::ChargeDashComponent>(a_player))
						{
							_maxSpeed = _pDash->dashSpeed;
						}
					}
					if (_maxSpeed <= 0.0f && a_pWorld->HasComponent<Component::MovementParamsComponent>(a_player))
					{
						if (const auto* _pMove = a_pWorld->RefData<Component::MovementParamsComponent>(a_player))
						{
							_maxSpeed = _pMove->moveSpeed;
						}
					}

					Math::Vector3 _velocity = Math::Vector3(_pVel->value);
					if (a_pWorld->HasComponent<Component::GroundStateComponent>(a_player))
					{
						if (const auto* _pGround = a_pWorld->RefData<Component::GroundStateComponent>(a_player))
						{
							if (_pGround->isGround) _velocity.y = 0.0f;
						}
					}

					a_hud.RefGauge(EHUDSubject::Player, EHUDGaugeKind::Speed) = {
						_velocity.Length() * MPS_TO_KMPH, _maxSpeed * MPS_TO_KMPH, true };
				}
			}

			if (a_pWorld->HasComponent<Component::WorldMatrixComponent>(a_player) &&
				a_pWorld->HasResource<Engine::Physics::PhysicsWorld>())
			{
				if (const auto* _pWorldMat = a_pWorld->RefData<Component::WorldMatrixComponent>(a_player))
				{
					Math::Ray _ray;
					_ray.origin = Math::Matrix(_pWorldMat->worldMat).Translation();
					_ray.origin.y += ALTITUDE_RAY_START_UP;
					_ray.direction = { 0.0f, -1.0f, 0.0f };
					_ray.maxDistance = ALTITUDE_RAY_MAX + ALTITUDE_RAY_START_UP;

					float _altitude = ALTITUDE_RAY_MAX;
					Engine::Physics::RayHit _hit = {};
					const auto& _physicsWorld = a_pWorld->GetResource<Engine::Physics::PhysicsWorld>();
					if (_physicsWorld.CastRay(_ray, static_cast<uint32_t>(Component::ECollisionLayer::StaticObject), a_player, _hit))
					{
						_altitude = std::max(_hit.distance - ALTITUDE_RAY_START_UP, 0.0f);
					}

					a_hud.RefGauge(EHUDSubject::Player, EHUDGaugeKind::Altitude) = { _altitude, ALTITUDE_RAY_MAX, true };
				}
			}
		}

		//==================================================================================
		// 1体ぶんのゲージの値を集める
		//----------------------------------------------------------------------------------
		// 持っていないコンポーネントのぶんは isValid が false のまま残る。
		// 「HPを出すゲージにロック中の敵を入れたが、その敵はHPを持っていない」
		// といった組み合わせでも、出す側は何も出さないだけで済む
		//==================================================================================
		void GatherGauges(
			Engine::ECS::World* a_pWorld,
			Engine::ECS::Entity a_entity,
			WorldResource::PlayerHUDResource& a_hud,
			WorldResource::EHUDSubject a_subject)
		{
			using WorldResource::EHUDGaugeKind;

			if (a_entity == Engine::ECS::Limits::INVALID_ENTITY) return;
			if (!a_pWorld->IsAliveEntity(a_entity)) return;

			if (a_pWorld->HasComponent<Component::HealthComponent>(a_entity))
			{
				if (const auto* _pHealth = a_pWorld->RefData<Component::HealthComponent>(a_entity))
				{
					a_hud.RefGauge(a_subject, EHUDGaugeKind::Health) = { _pHealth->currentHealth, _pHealth->maxHealth, true };
				}
			}

			if (a_pWorld->HasComponent<Component::BoostParamsComponent>(a_entity) &&
				a_pWorld->HasComponent<Component::BoostStateComponent>(a_entity))
			{
				const auto* _pParams = a_pWorld->RefData<Component::BoostParamsComponent>(a_entity);
				const auto* _pState = a_pWorld->RefData<Component::BoostStateComponent>(a_entity);
				if (_pParams && _pState)
				{
					a_hud.RefGauge(a_subject, EHUDGaugeKind::BoostFuel) = { _pState->currentFuel, _pParams->maxFuel, true };
				}
			}

			if (a_pWorld->HasComponent<Component::WeaponOverHeatComponent>(a_entity))
			{
				// 熱は「溜まるほど満タン」。色のしきい値も溜まった側で読むことになるので、
				// ゲージ側では危険色を残量の大きい側へ置くこと
				if (const auto* _pHeat = a_pWorld->RefData<Component::WeaponOverHeatComponent>(a_entity))
				{
					// オーバーヒート中(冷えて復帰するまで撃てない間)は使えない状態として渡す
					a_hud.RefGauge(a_subject, EHUDGaugeKind::Overheat) = { _pHeat->runtimeData.heat, _pHeat->limit, true, _pHeat->runtimeData.isOverheat };
				}
			}

			if (a_pWorld->HasComponent<Component::WeaponReloadComponent>(a_entity))
			{
				// 弾倉は「残弾 / 容量」。リロード中は進み具合で満ちていくように見せる
				if (const auto* _pReload = a_pWorld->RefData<Component::WeaponReloadComponent>(a_entity))
				{
					const float _capacity = static_cast<float>(_pReload->magazineMaxCapacity);
					const float _current = _pReload->runtimeData.isReload && _pReload->reloadTime > 0.0f
						? _capacity * std::clamp(_pReload->runtimeData.reloadTimer / _pReload->reloadTime, 0.0f, 1.0f)
						: static_cast<float>(_pReload->GetRemaining());
					a_hud.RefGauge(a_subject, EHUDGaugeKind::Magazine) = { _current, _capacity, true };
				}
			}

			if (a_pWorld->HasComponent<Component::ChargeDashComponent>(a_entity))
			{
				if (const auto* _pDash = a_pWorld->RefData<Component::ChargeDashComponent>(a_entity))
				{
					a_hud.RefGauge(a_subject, EHUDGaugeKind::ChargeDash) = { _pDash->chargeTimer, _pDash->chargeTime, true };
				}
			}

			if (a_pWorld->HasComponent<Component::MissileFireComponent>(a_entity))
			{
				// 次を撃てるまでの溜まり具合。撃ち切ってから waitTime かけて満ちていき、満タンで撃てる。
				// 一斉射の最中はまだ待ちが始まっていないので空にしておく
				if (const auto* _pFire = a_pWorld->RefData<Component::MissileFireComponent>(a_entity))
				{
					const float _wait = std::max(_pFire->waitTime, 0.0f);
					float _current = _wait;
					if (_pFire->IsFiring())			_current = 0.0f;
					else if (_pFire->IsWaiting())	_current = std::clamp(_wait - _pFire->runtimeData.waitTimer, 0.0f, _wait);

					// 待ち時間の無い武器は常に満タン(最大が 0 だと空に見えるので 1 で割る)
					a_hud.RefGauge(a_subject, EHUDGaugeKind::FireInterval) = (_wait > 0.0f)
						? WorldResource::HUDGaugeValue{ _current, _wait, true }
						: WorldResource::HUDGaugeValue{ _pFire->IsFiring() ? 0.0f : 1.0f, 1.0f, true };
				}
			}
		}

		/// <summary>
		/// 銃のロックオンの結果を HUD へ渡し、ロック中の敵を返す
		/// </summary>
		Engine::ECS::Entity GatherGunLock(Engine::ECS::World* a_pWorld, Engine::ECS::Entity a_player, WorldResource::PlayerHUDResource& a_hud)
		{
			Engine::ECS::Entity _lockedEnemy = Engine::ECS::Limits::INVALID_ENTITY;

			//==================================================================
			// 銃のロックオン
			//------------------------------------------------------------------
			// 射影もレティクルの内外判定も LockOnTargetSystem が済ませてある。
			// HUD で射影をやり直すと、条件のわずかな差で
			// 「枠は出ているのにロックされない」ズレが起きるので、結果をそのまま渡す
			//==================================================================
			if (a_pWorld->HasComponent<Component::LockOnTargetComponent>(a_player))
			{
				if (const auto* _pLockOn = a_pWorld->RefData<Component::LockOnTargetComponent>(a_player))
				{
					a_hud.aimReticle = { Math::Vector2(_pLockOn->reticleCenter), _pLockOn->reticleRadius, true };

					const int _count = std::clamp(
						_pLockOn->targetCount, 0, WorldResource::PlayerHUDResource::TARGET_MAX);

					for (int _i = 0; _i < _count; ++_i)
					{
						WorldResource::HUDTargetMark& _mark = a_hud.targets[_i];
						_mark.screenPos = Math::Vector2(_pLockOn->screenPos[_i]);
						_mark.isLocked = _pLockOn->IsLocked() && _pLockOn->targets[_i] == _pLockOn->lockedEntity;
					}
					a_hud.targetCount = _count;

					if (_pLockOn->IsLocked())
					{
						a_hud.isLocked = true;
						a_hud.lockedScreenPos = Math::Vector2(_pLockOn->lockedScreenPos);
						_lockedEnemy = _pLockOn->lockedEntity;
					}
				}
			}

			return _lockedEnemy;
		}

		/// <summary>
		/// ミサイルの溜めの結果を HUD へ渡す
		/// </summary>
		void GatherMissileCharge(Engine::ECS::World* a_pWorld, Engine::ECS::Entity a_player, WorldResource::PlayerHUDResource& a_hud)
		{
			//==================================================================
			// ミサイルの溜め(MissileSalvoSystem の結果)
			//==================================================================
			if (a_pWorld->HasComponent<Component::MissileLockComponent>(a_player))
			{
				if (const auto* _pMissile = a_pWorld->RefData<Component::MissileLockComponent>(a_player))
				{
					// 出すのは見た目の円。判定はこれに reticleScale を掛けたもの
					a_hud.missileReticle = { Math::Vector2(_pMissile->reticleCenter), _pMissile->reticleRadius, true };
					a_hud.isMissileCharging = _pMissile->IsAnyCharging();

					// 左右の肩で溜めた敵をまとめて並べる(枠を出すのは溜めている肩のぶんだけ)
					int _count = 0;
					for (const auto& _side : _pMissile->sides)
					{
						if (!_side.isCharging) continue;
						for (int _i = 0; _i < _side.lockCount; ++_i)
						{
							if (_count >= WorldResource::PlayerHUDResource::MISSILE_LOCK_MAX) break;
							a_hud.missileLockScreenPos[_count++] = Math::Vector2(_side.lockScreenPos[_i]);
						}
					}
					a_hud.missileLockCount = _count;
				}
			}
		}

		/// <summary>
		/// プレイヤー・ロック中の敵・武器のゲージを集める
		/// </summary>
		void GatherAllGauges(Engine::ECS::World* a_pWorld, Engine::ECS::Entity a_player, WorldResource::PlayerHUDResource& a_hud, Engine::ECS::Entity a_lockedEnemy)
		{
			//==================================================================
			// ゲージ : プレイヤー / ロック中の敵 / 左右の武器 / 左右の肩の武器
			//------------------------------------------------------------------
			// 武器はアタッチメントスロットが指す別のエンティティ。
			// 熱(オーバーヒート)は武器の側が持っているので、そこまで辿る
			//==================================================================
			Engine::ECS::Entity _rightWeapon = Engine::ECS::Limits::INVALID_ENTITY;
			Engine::ECS::Entity _leftWeapon = Engine::ECS::Limits::INVALID_ENTITY;
			Engine::ECS::Entity _rightShoulderWeapon = Engine::ECS::Limits::INVALID_ENTITY;
			Engine::ECS::Entity _leftShoulderWeapon = Engine::ECS::Limits::INVALID_ENTITY;

			if (a_pWorld->HasComponent<Component::AttachmentSlotsComponent>(a_player))
			{
				if (const auto* _pSlots = a_pWorld->RefData<Component::AttachmentSlotsComponent>(a_player))
				{
					_rightWeapon = _pSlots->rightWeapon.id;
					_leftWeapon = _pSlots->leftWeapon.id;
					_rightShoulderWeapon = _pSlots->missile.id;
					_leftShoulderWeapon = _pSlots->leftMissile.id;
				}
			}

			GatherGauges(a_pWorld, a_player, a_hud, WorldResource::EHUDSubject::Player);
			GatherGauges(a_pWorld, a_lockedEnemy, a_hud, WorldResource::EHUDSubject::LockedEnemy);
			GatherGauges(a_pWorld, _rightWeapon, a_hud, WorldResource::EHUDSubject::RightWeapon);
			GatherGauges(a_pWorld, _leftWeapon, a_hud, WorldResource::EHUDSubject::LeftWeapon);
			GatherGauges(a_pWorld, _rightShoulderWeapon, a_hud, WorldResource::EHUDSubject::RightShoulderWeapon);
			GatherGauges(a_pWorld, _leftShoulderWeapon, a_hud, WorldResource::EHUDSubject::LeftShoulderWeapon);
		}

		/// <summary>
		/// 手応え : プレイヤーの弾が当たったかを数える
		/// </summary>
		void CountPlayerHit(Engine::ECS::World* a_pWorld, Engine::ECS::Entity a_player, WorldResource::PlayerHUDResource& a_hud)
		{
			//==================================================================
			// 手応え : プレイヤーの弾が当たったか
			//------------------------------------------------------------------
			// 「自分が撃った弾か」は HitEvent.shooter(弾を撃った本体)で見る。
			// attacker は弾そのものなので、そちらでは判定できない。
			//
			// 数えるのはダメージが通る相手(HealthComponent を持つもの)に当てたときだけ。
			// 壁や地面に当てても手応えが出ると、当たった合図として意味を成さないため。
			// 同じフレームに何発当たっても進めるのは1回
			//==================================================================
			if (a_pWorld->HasResource<WorldResource::HitEventResource>())
			{
				const auto& _hitEvents = a_pWorld->GetResource<WorldResource::HitEventResource>();

				for (const WorldResource::HitEvent& _event : _hitEvents.events)
				{
					if (_event.shooter != a_player) continue;
					if (_event.victim == Engine::ECS::Limits::INVALID_ENTITY) continue;
					if (!a_pWorld->HasComponent<Component::HealthComponent>(_event.victim)) continue;

					++a_hud.hitSerial;
					break;
				}
			}
		}
	}

	//==========================================================================================
	// HUDGatherSystem
	//
	// HUD が出す値を毎フレーム集めて PlayerHUDResource へ置く。HUD はそこを読むだけにする。
	//
	// ・プレイヤーを探すのはここ1か所。以前は HUD ごとに ForEach で探し直していた
	//   (TargetBoxHUD / MissileLockBoxHUD / HitEffectHUD / UIGauge …)。
	//
	// ・PostUpdate に置く理由
	//     集める元は LockOnTargetSystem / MissileSalvoSystem(PostUpdate)、
	//     HealthSystem などが書く体力、当たり判定が積むヒットの一覧。
	//     どれも読むと宣言してあるので、書く側の後ろへ自動で回る(RAW の辺)。
	//     HUD(ObjectManager::Update)は PostUpdate の後なので、同じフレームの値が読める。
	//
	// ・ここは読むだけで、ゲームの状態は書かない。書くのは PlayerHUDResource だけ。
	//
	// ・カスタムタスクなのは、プレイヤー1体を起点に別エンティティ(ロック中の敵・武器)を
	//   引くため。チャンクごとに呼ばれる普通のタスクでは組みにくい。
	//==========================================================================================
	void HUDGatherSystem::Init(Engine::ECS::World& a_world)
	{
		a_world.CustomTask(
			Engine::ECS::ESystemPhase::PostUpdate,
			"HUDGatherSystem",
			Engine::ECS::ReadList<
				Component::PlayerControlTag,
				Component::LockOnTargetComponent,
				Component::MissileLockComponent,
				Component::AttachmentSlotsComponent,
				Component::HealthComponent,
				Component::BoostParamsComponent,
				Component::BoostStateComponent,
				Component::WeaponOverHeatComponent,
				Component::WeaponReloadComponent,
				Component::ChargeDashComponent,
				Component::MissileFireComponent,
				Component::ActualVelocityComponent,
				Component::MovementParamsComponent,
				Component::GroundStateComponent,
				Component::WorldMatrixComponent>{},
			Engine::ECS::WriteList<>{},
			[](const Engine::ECS::SystemContext& a_ctx)
			{
				Engine::ECS::World* _pWorld = a_ctx.pWorld;
				if (!_pWorld) return;
				if (!_pWorld->HasResource<WorldResource::PlayerHUDResource>()) return;

				auto& _hud = _pWorld->RefResource<WorldResource::PlayerHUDResource>();
				_hud.ClearFrame();

				//==================================================================
				// 操作しているプレイヤー(1体の想定。先に見つかったものを使う)
				//==================================================================
				_pWorld->ForEach<const Engine::ECS::ActiveTag, const Component::PlayerControlTag>(
					[&_hud](
						Engine::ECS::Chunk* a_pChunk,
						uint32_t a_count,
						const Engine::ECS::ActiveTag* /*a_activeTagArray*/,
						const Component::PlayerControlTag* /*a_playerTagArray*/
					)
					{
						if (_hud.HasPlayer() || a_count == 0) return;
						_hud.player = a_pChunk->entityData[0];
					}
				);

				if (!_hud.HasPlayer()) return;

				const Engine::ECS::Entity _player = _hud.player;
				const Engine::ECS::Entity _lockedEnemy = GatherGunLock(_pWorld, _player, _hud);

				GatherMissileCharge(_pWorld, _player, _hud);

				GatherAllGauges(_pWorld, _player, _hud, _lockedEnemy);

				// 高度と速さ(高度は真下へレイを打つ)
				GatherFlight(_pWorld, _player, _hud);

				CountPlayerHit(_pWorld, _player, _hud);
			}
		)
		// ヒットの一覧を読む(積むのは当たり判定系、消すのは次フレームの HitEventClearSystem)
		.ReadsResource<WorldResource::HitEventResource>()
		// 高度を測るレイを撃つ
		.ReadsResource<Engine::Physics::PhysicsWorld>()
		// 集めた答えの置き場
		.WritesResource<WorldResource::PlayerHUDResource>();
	}
}
