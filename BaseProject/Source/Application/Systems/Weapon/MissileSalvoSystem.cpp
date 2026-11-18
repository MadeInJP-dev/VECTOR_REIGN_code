#include "MissileSalvoSystem.h"

#include "Engine/ECS/World/World.h"
#include "Engine/Graphics/GraphicsEngine.h"
#include "Engine/Physics/PhysicsWorld.h"

#include "Application/Components/Enemy/EnemyTag.h"
#include "Application/Components/Boid/PlatoonLeaderComponent.h"
#include "Application/Components/Combat/AimPointComponent.h"
#include "Application/Components/Combat/HealthComponent.h"
#include "Application/Components/Camera/ProjMatComponent.h"
#include "Application/Components/Combat/ActionIntentComponent.h"
#include "Application/Components/Combat/AimResultComponent.h"
#include "Application/Components/Attachment/AttachmentSlotsComponent.h"
#include "Application/Components/Weapon/Shoulder/MissileLockComponent.h"
#include "Application/Components/Weapon/Shoulder/MissileFireComponent.h"
#include "Application/Components/Transform/WorldMatrixComponent.h"
#include "Application/Components/Physics/ColliderComponent.h"

#include "Application/WorldResource/SingletonEntityResource.h"

#include "Application/Components/Input/ControllerDrivenTag.h"


//==========================================================================================
// MissileSalvoSystem
//
// ミサイルキー(ActionIntentComponent::isMissileHold)を
//   押している間 … コンバットレティクルの円に入った敵を MissileLockComponent へ溜める
//   離した瞬間   … 溜めた相手を、肩の武器(右肩はスロットの missile、左肩は leftMissile)の MissileFireComponent へ要求として渡す
// 右肩(isMissileHold / E)と左肩(isLeftMissileHold / Q)は別々に溜めて撃つ。
// 実際に撃つのは武器の側(MissileFireSystem)。何発を・どの間隔で撃つかも武器が持つ。
//
// ・PostUpdate に置く理由
//     収集はスクリーン座標で行うので、カメラと敵の「今フレームの」ワールド行列が要る。
//     WorldMatrixComponent を読むので CalcMatrixSystem /
//     CommitHierarchyWorldMatrixSystem より自動的に後ろへ回る(LockOnTargetSystem と同じ)。
// ・溜められる数は肩の武器の発射数まで。武器が付いていない・撃っている最中・待ち時間中は溜めない
//   (撃ち終わる前に溜め直せてしまうため)。
// ・ボスは溜め方が違う(相手が最初からプレイヤー1体に決まっている)ので除外する。
//==========================================================================================

namespace App::System
{
	namespace
	{
		// 新しくロックできる候補
		struct LockCandidate
		{
			Engine::ECS::Entity entity = Engine::ECS::Limits::INVALID_ENTITY;
			Math::Vector3 worldPos = {};
			Math::Vector2 screenPos = {};
			float centerDistSq = 0.0f;	// レティクルの中心からの距離(px)の2乗
		};

		// ロック済みの相手ごとに、このフレームで円の内側に見えたか(locks[] と同じ並び)
		using LockSeenArray = std::array<bool, Component::MissileLockComponent::MISSILE_MAX>;

		// スクリーン座標へ移すのに使うカメラの情報
		struct MissileViewContext
		{
			Math::Matrix viewProjMat = {};
			Math::Vector3 cameraPos = {};
			bool hasCamera = false;
			float width = 0.0f;
			float height = 0.0f;
			const Engine::Physics::PhysicsWorld* pPhysicsWorld = nullptr;	// 物理ワールドが無いシーンでは nullptr
		};

		// 1回の収集で変わらない条件
		struct LockQuery
		{
			Math::Vector3 selfPos = {};
			Math::Vector2 reticleCenter = {};
			float reticleRadius = 0.0f;
			int lockMax = 0;
		};

		/// <summary>
		/// アクティブカメラの ViewProj と、地形の判定に使う物理ワールドを集める
		/// </summary>
		MissileViewContext BuildViewContext(const Engine::ECS::SystemContext& a_ctx, float a_width, float a_height)
		{
			//==================================================================
			// アクティブカメラから ViewProj を作る(LockOnTargetSystem と同じ)
			//==================================================================
			Math::Matrix _viewProjMat = Math::Matrix::Identity();
			Math::Vector3 _cameraPos = {};
			bool _hasCamera = false;

			// どのカメラで映しているかは CameraStartSystem が決めて
			// SingletonEntityResource へ置いてあるので、ここでは探さずに引くだけ
			if (a_ctx.pWorld->HasResource<WorldResource::SingletonEntityResource>())
			{
				const Engine::ECS::Entity _camera =
					a_ctx.pWorld->RefResource<WorldResource::SingletonEntityResource>().mainCamera;

				if (_camera != Engine::ECS::Limits::INVALID_ENTITY &&
					a_ctx.pWorld->IsAliveEntity(_camera) &&
					a_ctx.pWorld->HasComponent<Component::ProjMatComponent>(_camera) &&
					a_ctx.pWorld->HasComponent<Component::WorldMatrixComponent>(_camera))
				{
					const auto* _pProjMat  = a_ctx.pWorld->RefData<Component::ProjMatComponent>(_camera);
					const auto* _pWorldMat = a_ctx.pWorld->RefData<Component::WorldMatrixComponent>(_camera);

					if (_pProjMat && _pWorldMat)
					{
						const Math::Matrix _camWorldMat = _pWorldMat->worldMat;

						_viewProjMat = _camWorldMat.Invert() * _pProjMat->projMat;
						_cameraPos   = _camWorldMat.Translation();
						_hasCamera   = true;
					}
				}
			}

			// 地形に隠れているかを見るレイ(物理ワールドが無いシーンでは見ない)
			const Engine::Physics::PhysicsWorld* _pPhysicsWorld =
				a_ctx.pWorld->HasResource<Engine::Physics::PhysicsWorld>() ? &a_ctx.pWorld->GetResource<Engine::Physics::PhysicsWorld>() : nullptr;

			return { _viewProjMat, _cameraPos, _hasCamera, a_width, a_height, _pPhysicsWorld };
		}

		/// <summary>
		/// 消滅した敵と撃破済みの敵をロックから外す(前へ詰める)
		/// </summary>
		void RemoveInvalidLocks(const Engine::ECS::SystemContext& a_ctx, Component::MissileLockComponent::Side& a_side)
		{
			int _write = 0;
			for (int _r = 0; _r < a_side.lockCount; ++_r)
			{
				const Engine::ECS::Entity _e = a_side.locks[_r];
				if (_e == Engine::ECS::Limits::INVALID_ENTITY) continue;
				if (!a_ctx.pWorld->HasComponent<Component::WorldMatrixComponent>(_e)) continue;
				if (Component::IsDeadEntity(*a_ctx.pWorld, _e)) continue;

				a_side.locks[_write]         = _e;
				a_side.lockScreenPos[_write] = a_side.lockScreenPos[_r];
				++_write;
			}
			a_side.lockCount = _write;
		}

		/// <summary>
		/// このフレームで円の内側に見えなかったロックを外す(前へ詰める)
		/// </summary>
		/// <param name="a_side">外す側の肩</param>
		/// <param name="a_seen">ロック済みの相手ごとに、円の内側に見えたか</param>
		void RemoveUnseenLocks(Component::MissileLockComponent::Side& a_side, const LockSeenArray& a_seen)
		{
			int _write = 0;
			for (int _r = 0; _r < a_side.lockCount; ++_r)
			{
				if (!a_seen[static_cast<size_t>(_r)]) continue;

				a_side.locks[_write]         = a_side.locks[_r];
				a_side.lockScreenPos[_write] = a_side.lockScreenPos[_r];
				++_write;
			}
			a_side.lockCount = _write;
		}

		/// <summary>
		/// 相手がレティクルの内側なら、候補に積むか、ロック済みの座標を更新して「見えた」印を付ける
		/// </summary>
		void TryAddLockCandidate(
			const Engine::ECS::SystemContext& a_ctx,
			const MissileViewContext& a_view,
			const Component::MissileLockComponent& a_missile,
			const LockQuery& a_query,
			Component::MissileLockComponent::Side& a_side,
			LockSeenArray& a_ioSeen,
			Engine::ECS::Entity a_entity,
			const Math::Vector3& a_lockPos,
			std::vector<LockCandidate>& a_ioCandidateVec)
		{
			// 撃破済み(死亡モーションで落ちている途中)はロックしない
			if (Component::IsDeadEntity(*a_ctx.pWorld, a_entity)) return;

			Math::Vector3 _worldPos = a_lockPos;
			_worldPos.y += a_missile.targetOffsetY;

			// 距離で足切り(0 以下なら距離では切らない)
			if (a_missile.maxDistance > 0.0f)
			{
				if ((_worldPos - a_query.selfPos).Length() > a_missile.maxDistance) return;
			}

			// ワールド → スクリーン
			Math::Vector4 _clipPos = Math::Vector4::Transform(_worldPos, a_view.viewProjMat);

			// w <= 0 はカメラ後方。割ると画面内へ折り返して映るので弾く
			if (_clipPos.w <= 1e-4f) return;

			const float _invW = 1.0f / _clipPos.w;
			const Math::Vector3 _ndc = {
				_clipPos.x * _invW, _clipPos.y * _invW, _clipPos.z * _invW };

			// ニア/ファーの外は狙わない(DirectXの深度は0..1)
			if (_ndc.z < 0.0f || _ndc.z > 1.0f) return;

			// 画面の外は狙わない(円が画面からはみ出していても)
			if (_ndc.x < -1.0f || _ndc.x > 1.0f || _ndc.y < -1.0f || _ndc.y > 1.0f) return;

			// NDC(中心原点/Y上向き) → ピクセル(左上原点/Y下向き)
			const Math::Vector2 _screenPos = {
				(_ndc.x * 0.5f + 0.5f) * a_view.width,
				(0.5f - _ndc.y * 0.5f) * a_view.height
			};

			// レティクルの内側か
			const float _centerDistSq = (_screenPos - a_query.reticleCenter).LengthSquared();
			if (_centerDistSq > a_query.reticleRadius * a_query.reticleRadius) return;

			// すでにロック済みなら座標を更新し(HUD 用)、円の内側に見えた印を付ける
			for (int _l = 0; _l < a_side.lockCount; ++_l)
			{
				if (a_side.locks[_l] != a_entity) continue;
				a_side.lockScreenPos[_l] = _screenPos;
				a_ioSeen[static_cast<size_t>(_l)] = true;
				return;
			}

			// 新規は候補に積むだけ。選ぶのは全員を見て、円から出たロックを外してから。
			// ここで空きを見ないのは、出たロックが外れて空いたぶんにも入れるようにするため
			a_ioCandidateVec.push_back({ a_entity, _worldPos, _screenPos, _centerDistSq });
		}

		/// <summary>
		/// 敵と小隊長から、ロックできる候補を集める
		/// </summary>
		void CollectLockCandidates(
			const Engine::ECS::SystemContext& a_ctx,
			const MissileViewContext& a_view,
			const Component::MissileLockComponent& a_missile,
			const LockQuery& a_query,
			Component::MissileLockComponent::Side& a_side,
			LockSeenArray& a_ioSeen,
			std::vector<LockCandidate>& a_ioCandidateVec)
		{
			auto _tryLock = [&](Engine::ECS::Entity a_entity, const Math::Vector3& a_lockPos)
			{
				TryAddLockCandidate(a_ctx, a_view, a_missile, a_query, a_side, a_ioSeen, a_entity, a_lockPos, a_ioCandidateVec);
			};

			// 敵
			a_ctx.pWorld->ForEach<const Engine::ECS::ActiveTag, const Component::EnemyTag, const Component::WorldMatrixComponent>(
				[&](
					Engine::ECS::Chunk* a_pEnemyChunk,
					uint32_t a_enemyCount,
					const Engine::ECS::ActiveTag* /*a_activeTagArray*/,
					const Component::EnemyTag* /*a_enemyTagArray*/,
					const Component::WorldMatrixComponent* a_enemyWorldMatArray
				)
				{
					for (uint32_t _e = 0; _e < a_enemyCount; ++_e)
					{
						_tryLock(a_pEnemyChunk->entityData[_e], Math::Matrix(a_enemyWorldMatArray[_e].worldMat).Translation());
					}
				}
			);

			// ボイドボス(ワーム)の小隊長。
			// 小隊長自身は見えず当たりも無く、ボイドは小隊長を遅れて追うので群れから離れている。
			// 判定とロック枠は小隊長の狙点(PlatoonAimPointSystem が群れの中心に近いボイドへ合わせる)で取り、
			// ミサイルも同じ点を追う(GetAimPointPos)。当たったボイドの爆風で周りごと削る。
			// 小隊長は EnemyTag を持たない(敵の AI や弾の敵味方の判定が EnemyTag を見るので付けない)ので別に集める
			a_ctx.pWorld->ForEach<const Engine::ECS::ActiveTag, const Component::PlatoonLeaderComponent, const Component::WorldMatrixComponent>(
				[&](
					Engine::ECS::Chunk* a_pLeaderChunk,
					uint32_t a_leaderCount,
					const Engine::ECS::ActiveTag* /*a_activeTagArray*/,
					const Component::PlatoonLeaderComponent* /*a_leaderArray*/,
					const Component::WorldMatrixComponent* a_leaderWorldMatArray
				)
				{
					for (uint32_t _e = 0; _e < a_leaderCount; ++_e)
					{
						const Engine::ECS::Entity _leader = a_pLeaderChunk->entityData[_e];
						_tryLock(_leader, Component::GetAimPointPos(*a_ctx.pWorld, _leader, Math::Matrix(a_leaderWorldMatArray[_e].worldMat)));
					}
				}
			);
		}

		/// <summary>
		/// 中心に近い候補から、地形に隠れていない相手をロックする
		/// </summary>
		void ConfirmLocks(
			const MissileViewContext& a_view,
			Engine::ECS::Entity a_self,
			int a_lockMax,
			Component::MissileLockComponent::Side& a_side,
			std::vector<LockCandidate>& a_candidateVec)
		{
			//----------------------------------------------------------
			// 中心に近い候補から、空いているぶんだけロックする(1体につき1つ)
			//----------------------------------------------------------
			std::sort(a_candidateVec.begin(), a_candidateVec.end(),
				[](const LockCandidate& a_lhs, const LockCandidate& a_rhs) { return a_lhs.centerDistSq < a_rhs.centerDistSq; });

			for (const LockCandidate& _candidate : a_candidateVec)
			{
				if (a_side.lockCount >= a_lockMax) break;

				// 地形に隠れていれば外す : カメラから相手までのレイが手前で地形に当たるか
				if (a_view.pPhysicsWorld)
				{
					const Math::Vector3 _toTarget = _candidate.worldPos - a_view.cameraPos;
					const float _dist = _toTarget.Length();

					// 相手の体の表面ぶん(ボイドの判定半径ほど)は手前で当たっても隠れていない扱いにする
					constexpr float SURFACE_MARGIN = 1.0f;
					if (_dist > SURFACE_MARGIN)
					{
						Math::Ray _ray = {};
						_ray.origin      = a_view.cameraPos;
						_ray.direction   = _toTarget / _dist;
						_ray.maxDistance = _dist - SURFACE_MARGIN;

						Engine::Physics::RayHit _hit = {};
						if (a_view.pPhysicsWorld->CastRay(_ray, static_cast<uint32_t>(Component::ECollisionLayer::StaticObject), a_self, _hit)) continue;
					}
				}

				a_side.locks[a_side.lockCount]         = _candidate.entity;
				a_side.lockScreenPos[a_side.lockCount] = _candidate.screenPos;
				++a_side.lockCount;
			}
		}

		/// <summary>
		/// キーを押している間、円に入った相手を溜める
		/// </summary>
		void ChargeLocks(
			const Engine::ECS::SystemContext& a_ctx,
			const MissileViewContext& a_view,
			Engine::ECS::Entity a_self,
			const Math::Vector3& a_selfPos,
			const Component::MissileFireComponent* a_pPodFire,
			const Component::MissileLockComponent& a_missile,
			Component::MissileLockComponent::Side& a_side,
			std::vector<LockCandidate>& a_ioCandidateVec)
		{
			a_side.isCharging = true;

			// 判定の円 : 見た目の半径(reticleRadius)× 判定の倍率(reticleScale)
			const Math::Vector2 _reticleCenter = a_missile.reticleCenter;
			const float _reticleRadius = a_missile.GetActiveReticleRadius();
			const int   _lockMax       = a_pPodFire->GetActiveBurstNum();
			const LockQuery _query = { a_selfPos, _reticleCenter, _reticleRadius, _lockMax };

			//----------------------------------------------------------
			// 消滅した敵と撃破済みの敵をロックから外す(前へ詰める)
			//----------------------------------------------------------
			RemoveInvalidLocks(a_ctx, a_side);

			//----------------------------------------------------------
			// 円の内側に居る相手を溜める
			// ロックした相手でも、円から出たら(画面の外・遠すぎ・カメラの後ろも)外す。
			// 離した瞬間に円の中に居る相手だけを撃つため。
			//
			// 新しくロックする相手は、見つけた順ではなくレティクルの中心に近い順に選ぶ。
			// 見つけた順だと、ワームの小隊長のように列で並ぶ相手は頭から埋まり、
			// 画面に映っている尾の側へ回らないため。
			// 判定の円が画面からはみ出す設定もあり得るので、
			// 画面の外と、地形に隠れている相手(地中に潜った体など)は新しくロックしない
			//----------------------------------------------------------
			LockSeenArray _seen = {};
			a_ioCandidateVec.clear();
			CollectLockCandidates(a_ctx, a_view, a_missile, _query, a_side, _seen, a_ioCandidateVec);
			RemoveUnseenLocks(a_side, _seen);
			ConfirmLocks(a_view, a_self, _lockMax, a_side, a_ioCandidateVec);
		}

		/// <summary>
		/// 溜めた相手を肩の武器への要求として書く
		/// </summary>
		void RequestFire(
			const Engine::ECS::SystemContext& a_ctx,
			Engine::ECS::Entity a_self,
			const Math::Matrix& a_selfMat,
			Component::MissileFireComponent* a_pPodFire,
			const Component::MissileLockComponent& a_missile,
			const Component::MissileLockComponent::Side& a_side)
		{
			auto& _req = a_pPodFire->request;
			const int _lockCount = std::clamp(a_side.lockCount, 0, Component::MissileLockComponent::MISSILE_MAX);
			for (int _l = 0; _l < _lockCount; ++_l)
			{
				_req.targets[_l] = a_side.locks[_l];
			}
			_req.targetCount = _lockCount;
			_req.targetOffsetY = a_missile.targetOffsetY;

			//----------------------------------------------------------
			// ロックした相手が居ない弾が飛ぶ向き。
			//   狙点(カメラのレイ)があればそちら、無ければ自機の前方(+Z)。
			//   相手が居る弾は、武器がその相手への向きを基準に散らす。
			//----------------------------------------------------------
			Math::Vector3 _aimDir = { a_selfMat._31, a_selfMat._32, a_selfMat._33 };	// 左手系 +Z = 前方
			if (const auto* _pAim = a_ctx.pWorld->RefData<Component::AimResultComponent>(a_self))
			{
				if (_pAim->isValid)
				{
					Math::Vector3 _d(_pAim->dir);
					if (_d.LengthSquared() > 1e-8f) _aimDir = _d;
				}
			}
			_req.aimDir = _aimDir;
			_req.isRequested = true;
		}

		/// <summary>
		/// 肩1つぶんの溜めと発射の要求
		/// </summary>
		void UpdateShoulder(
			const Engine::ECS::SystemContext& a_ctx,
			const MissileViewContext& a_view,
			Engine::ECS::Entity a_self,
			int a_sideIndex,
			const Component::AttachmentSlotsComponent& a_slots,
			const Component::ActionIntentComponent& a_intent,
			const Component::WorldMatrixComponent& a_selfWorld,
			Component::MissileLockComponent& a_missile,
			std::vector<LockCandidate>& a_ioCandidateVec)
		{
			const bool _isRight = (a_sideIndex == Component::MissileLockComponent::RightShoulder);
			Component::MissileLockComponent::Side& _side = a_missile.sides[a_sideIndex];

			// 肩の武器(右肩 = スロットの missile / 左肩 = leftMissile)。付いていなければ溜めも発射もしない
			Component::MissileFireComponent* _pPodFire = nullptr;
			const Engine::ECS::Entity _pod = _isRight ? a_slots.missile.id : a_slots.leftMissile.id;
			if (_pod != Engine::ECS::Limits::INVALID_ENTITY && a_ctx.pWorld->IsAliveEntity(_pod))
			{
				_pPodFire = a_ctx.pWorld->RefData<Component::MissileFireComponent>(_pod);
			}
			const bool _isPodReady = _pPodFire && _pPodFire->IsReady();

			const Math::Matrix& _pm = a_selfWorld.worldMat;
			const Math::Vector3 _selfPos = { _pm._41, _pm._42, _pm._43 };

			//==============================================================
			// 1. ターゲットの収集
			//--------------------------------------------------------------
			// 押している間だけ溜める。発射中とクールダウン中は次の収集を
			// 始めさせない(撃ち終わる前に溜め直せてしまうため)
			//==============================================================
			// 押し離しの検出は入力そのもので見る。溜められるかどうか(_canCharge)を
			// 混ぜると、クールダウンに入った次のフレームが「離した」扱いになってしまう
			const bool _rawHold = _isRight ? a_intent.isMissileHold : a_intent.isLeftMissileHold;
			const bool _canCharge = _isPodReady && a_view.hasCamera;
			const bool _isHold = _rawHold && _canCharge;

			if (_isHold)
			{
				ChargeLocks(a_ctx, a_view, a_self, _selfPos, _pPodFire, a_missile, _side, a_ioCandidateVec);
			}
			else
			{
				_side.isCharging = false;
			}

			//==============================================================
			// 2. 離した瞬間 : 肩の武器へ要求を出す
			//--------------------------------------------------------------
			// 溜めた相手を渡すだけ。何発をどの相手へ割り振るか(足りなければ使い回す)は
			// 武器の側が決める。1つもロックできていない時は、既定では誘導なしで撃つ
			// (requireLock を立てると撃たない)。
			//==============================================================
			const bool _released = _side.wasHold && !_rawHold;
			_side.wasHold = _rawHold;

			if (!_released) return;

			// 溜めていたのは前のフレームまで(このフレームは離しているので ChargeLocks を通らない)。
			// 前のフレームで円から出た相手はその場で外れているので、残っているのは離す直前に円の中に居た相手
			if (_isPodReady && (!a_missile.requireLock || _side.lockCount > 0))
			{
				RequestFire(a_ctx, a_self, _pm, _pPodFire, a_missile, _side);
			}

			// 溜めたぶんは撃つ / 撃たないに関わらず捨てる
			_side.lockCount  = 0;
			_side.isCharging = false;
		}
	}

	void MissileSalvoSystem::Init(Engine::ECS::World& a_world)
	{
		a_world.ActiveTask<Component::MissileLockComponent, const Component::AttachmentSlotsComponent,
			const Component::ActionIntentComponent, const Component::WorldMatrixComponent>(
			Engine::ECS::ESystemPhase::PostUpdate,
			"MissileSalvoSystem",
			[](
				Engine::ECS::Chunk* a_pChunk,
				uint32_t a_count,
				const Engine::ECS::SystemContext& a_ctx,
				std::span<Component::MissileLockComponent> a_missileArray,
				std::span<const Component::AttachmentSlotsComponent> a_slotsArray,
				std::span<const Component::ActionIntentComponent> a_intentArray,
				std::span<const Component::WorldMatrixComponent> a_worldMatArray
			)
			{
				if (a_count == 0) return;
				if (!a_ctx.pServices || !a_ctx.pServices->pGraphicsEngine) return;

				// スクリーン解像度(px) : HUD の SubmitUI がピクセル座標を解釈する基準と合わせる
				const auto* _pGraphicsEngine = a_ctx.pServices->pGraphicsEngine;
				const float _w = static_cast<float>(_pGraphicsEngine->GetRenderWidth());
				const float _h = static_cast<float>(_pGraphicsEngine->GetRenderHeight());
				if (_w <= 0.0f || _h <= 0.0f) return;

				const MissileViewContext _view = BuildViewContext(a_ctx, _w, _h);

				const Math::Vector2 _defaultCenter = { _w * 0.5f, _h * 0.5f };

				// 新しくロックできる候補(使い回す)
				std::vector<LockCandidate> _candidateVec;

				for (size_t _i = 0; _i < a_count; ++_i)
				{
					Component::MissileLockComponent&           _missile   = a_missileArray[_i];
					const Component::AttachmentSlotsComponent& _slots     = a_slotsArray[_i];
					const Component::ActionIntentComponent&    _intent    = a_intentArray[_i];
					const Component::WorldMatrixComponent&     _selfWorld = a_worldMatArray[_i];

					const Engine::ECS::Entity _self = a_pChunk->entityData[_i];

					// 収集の円は画面中央。中心は HUD がレティクルを出す位置にもなるので書いておく
					// (以前は CombatReticleHUD が円を書き込んでいたが、
					//  それだと HUD を置き忘れたシーンで判定が変わるので、こちらを正解にした)
					_missile.reticleCenter = _defaultCenter;

					//==============================================================
					// 肩ごとに溜めて撃つ。右肩(E)と左肩(Q)は別々に溜め、別々の武器へ要求を出す。
					// 判定の円・距離・狙う高さは左右で同じ
					//==============================================================
					for (int _s = 0; _s < Component::MissileLockComponent::SIDE_COUNT; ++_s)
					{
						UpdateShoulder(a_ctx, _view, _self, _s, _slots, _intent, _selfWorld, _missile, _candidateVec);
					}
				}
			},
			Engine::ECS::Exclude<Component::ControllerDrivenTag>{}
		)
		// 絞り込みに使わない読み書き : カメラ・敵と小隊長の一覧と位置・狙点・死亡判定を読み、肩の武器へ要求を書く
		.Reads<Component::ProjMatComponent, Component::WorldMatrixComponent, Component::EnemyTag, Component::PlatoonLeaderComponent, Component::AimPointComponent, Component::AimResultComponent, Component::HealthComponent>()
		.Writes<Component::MissileFireComponent>()
		.ReadsResource<WorldResource::SingletonEntityResource>()
		// 地形に隠れているかを見るレイ
		.ReadsResource<Engine::Physics::PhysicsWorld>();
	}
}
