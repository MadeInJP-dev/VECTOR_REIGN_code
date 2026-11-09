#include "EnemyMoveIntentSystem.h"

#include "Engine/ECS/World/World.h"

#include "Application/Components/Combat/TargetEntityComponent.h"
#include "Application/Components/Enemy/PatrolComponent.h"
#include "Application/Components/Movement/MoveIntentComponent.h"
#include "Application/Components/Transform/LocalTransformComponent.h"
#include "Application/Components/Transform/WorldMatrixComponent.h"


namespace App::System
{
	//==============================================================================
	// EnemyMoveIntentSystem
	//
	// 敵の「行動決定」をプレイヤーの入力と同じ帯(PreUpdate)で行い、結果を
	// MoveIntentComponent(世界空間・水平)へ書く。プレイヤーの InputMoveSystem に相当。
	//
	//   戦闘中(isFind == true) : stopDistance(±keepMargin)の間合いを保つ。遠ければ詰め、
	//                            近づかれすぎたら後ずさりし、間合いの内では止まる。
	//                            同時に「最後に見た位置」を毎フレーム記録しておく。
	//   離脱(戦闘 → 非戦闘)   : 最後に見た位置へ向かい(MoveTo)、着いたら見渡す(LookAround)。
	//                            見渡し中に再び戦闘距離へ入らなければ徘徊へ戻る。
	//   非戦闘(isFind == false): ランダム方向へ歩く → 立ち止まって首を振る、を繰り返す。
	//
	// ※ 戦闘に入る/抜ける判定は距離のみ(SearchPlayerSystem)。視界コーンは廃止した。
	//
	// ・方向の選択と「見失い探索のフェーズ進行」だけをここで行う。
	//   死亡中に止めるのは DeathStateSystem(移動入力を消す)の担当。
	// ・フェーズ(PatrolComponent.lostPhase)は LookAroundSystem(見失い探索中の旋回)が読む。
	//   PatrolComponent を読むだけなので本システムの後ろに回る。
	// ・MoveIntent は敵の場合「世界空間の水平方向 × throttle(0..1)」を意味する
	//   (プレイヤーはカメラ相対。消費側が別システムなので解釈を分けてよい)。
	//   実速度への変換は EnemyMovementSystem が行う。
	//==============================================================================
	namespace
	{
		/// <summary>
		/// 追跡 : プレイヤー方向へ進み、間合いを保つ
		/// </summary>
		void ChaseTarget(
	const Engine::ECS::SystemContext& a_ctx,
	const Component::TargetEntityComponent& a_target,
	const Component::LocalTransformComponent& a_trs,
	Component::PatrolComponent& a_patrol,
	Math::Vector3& a_outMoveDir,
	float& a_outThrottle)
		{
			// 見つけている間は探索フェーズを解除しておく
			// (再発見 → 追跡へ戻すのは FSM 側の SeePlayer が担当)
			a_patrol.lostPhase = Component::ELostPhase::None;
			a_patrol.lostTimer = 0.0f;

			if (a_target.targetEntity != Engine::ECS::Limits::INVALID_ENTITY &&
				a_ctx.pWorld->HasComponent<Component::WorldMatrixComponent>(a_target.targetEntity))
			{
				if (const auto* _pPlayerWorld =
					a_ctx.pWorld->RefData<Component::WorldMatrixComponent>(a_target.targetEntity))
				{
					Math::Vector3 _playerPos = Math::Matrix(_pPlayerWorld->worldMat).Translation();

					// 見失ったときに向かう地点として、見えている間ずっと更新しておく
					a_patrol.lastSeenPos = { _playerPos.x, _playerPos.y, _playerPos.z };

					Math::Vector3 _to = _playerPos - Math::Vector3(a_trs.pos);
					_to.y = 0.0f;	// 水平のみ

					float _lenSq = _to.LengthSquared();
					if (_lenSq > 1e-6f)
					{
						// 遠隔攻撃なので間合いを保つ(距離は SearchPlayer 計算済み)
						//   遠い → 詰める / 近い → 下がる / 間 → 止まる
						//
						// 保つ間合いは攻撃可能距離の内側であること。外で止まると
						// 永久に攻撃圏へ入れず、追従したまま撃たなくなる。
						// stopDistance がそれより外なら攻撃圏の内側へ寄せる。
						// 上限は「止まる上限(keep + keepMargin)が攻撃可能距離より
						// keepMargin ぶん内側」になる値。境界ちょうどで止まると
						// 攻撃可能/不能を往復してしまうため。
						const float _keep = (std::max)(0.0f,
							(std::min)(a_patrol.stopDistance, a_target.attackDistance - a_patrol.keepMargin * 2.0f));

						const float _far  = _keep + a_patrol.keepMargin;
						const float _near = _keep - a_patrol.keepMargin;

						if (a_target.distance > _far)
						{
							a_outMoveDir  = _to / std::sqrt(_lenSq);
							a_outThrottle = a_patrol.chaseThrottle;
						}
						else if (a_target.distance < _near)
						{
							// プレイヤーを向いたまま後ずさりする(向きは FaceTargetSystem)
							a_outMoveDir  = -_to / std::sqrt(_lenSq);
							a_outThrottle = a_patrol.backThrottle;
						}
					}
				}
			}
		}

		/// <summary>
		/// 最後に見た地点へ向かう
		/// </summary>
		void MoveToLastSeen(const Component::LocalTransformComponent& a_trs, Component::PatrolComponent& a_patrol, float a_dt, Math::Vector3& a_outMoveDir, float& a_outThrottle)
		{
			a_patrol.lostTimer += a_dt;

			Math::Vector3 _to = Math::Vector3(a_patrol.lastSeenPos) - Math::Vector3(a_trs.pos);
			_to.y = 0.0f;
			float _lenSq = _to.LengthSquared();

			// 到着した / いつまでも辿り着けない(壁の向こうなど)なら見渡しへ
			const float _arrive = a_patrol.lostArriveDistance;
			if (_lenSq <= (_arrive * _arrive) || a_patrol.lostTimer >= a_patrol.lostMoveTimeout)
			{
				a_patrol.lostPhase = Component::ELostPhase::LookAround;
				a_patrol.lostTimer = 0.0f;

				// 見渡しの基準は「到着したときに向いている方向」
				// 左手系 +Z 前方: Yaw = atan2(x, z)
				Math::Vector3 _forward = Math::Vector3::Transform(
					Math::Vector3(0.0f, 0.0f, 1.0f), Math::Quaternion(a_trs.quat));
				a_patrol.lookAroundYaw = std::atan2(_forward.x, _forward.z);
			}
			else
			{
				a_outMoveDir  = _to / std::sqrt(_lenSq);
				a_outThrottle = a_patrol.lostThrottle;
			}
		}

		/// <summary>
		/// その場で見渡し、時間が来たら徘徊へ戻る
		/// </summary>
		void LookAroundInPlace(Component::PatrolComponent& a_patrol, float a_dt)
		{
			a_patrol.lostTimer += a_dt;

			if (a_patrol.lostTimer >= a_patrol.lookAroundTime)
			{
				// 見つけられなかった → 徘徊へ戻る
				a_patrol.lostPhase   = Component::ELostPhase::None;
				a_patrol.lostTimer   = 0.0f;

				// さんざん見渡した後なので、立ち止まらずに
				// 次のフレームで方向を選び直して歩き出させる
				a_patrol.patrolPhase = Component::EPatrolPhase::Pause;
				a_patrol.wanderTimer = 0.0f;
			}
		}

		/// <summary>
		/// 徘徊 : 「ランダム方向へ歩く → 立ち止まって首を振る」の繰り返し(旋回は LookAroundSystem)
		/// </summary>
		void Wander(const Component::LocalTransformComponent& a_trs, Component::PatrolComponent& a_patrol, float a_dt, Math::Vector3& a_outMoveDir, float& a_outThrottle)
		{
			a_patrol.wanderTimer -= a_dt;
			if (a_patrol.wanderTimer <= 0.0f)
			{
				if (a_patrol.patrolPhase == Component::EPatrolPhase::Move)
				{
					// 歩き終わり → その場で立ち止まる
					// 首振りの基準は「立ち止まったときに向いている方向」
					Math::Vector3 _forward = Math::Vector3::Transform(
						Math::Vector3(0.0f, 0.0f, 1.0f), Math::Quaternion(a_trs.quat));
					a_patrol.patrolLookYaw = std::atan2(_forward.x, _forward.z);

					a_patrol.patrolPhase = Component::EPatrolPhase::Pause;
					a_patrol.wanderTimer = a_patrol.patrolPauseTime;
				}
				else
				{
					// 見終わり → 次の方向を選んで歩き出す
					// 徘徊方向は Math::Random から引く(乱数はユーティリティへ集約)
					float _a = Math::Random::Float(0.0f, DirectX::XM_2PI);
					a_patrol.wanderDir = { std::sin(_a), 0.0f, std::cos(_a) };

					a_patrol.patrolPhase = Component::EPatrolPhase::Move;
					a_patrol.wanderTimer = a_patrol.retargetInterval;
				}
			}

			// 立ち止まっている間は動かない
			if (a_patrol.patrolPhase == Component::EPatrolPhase::Move)
			{
				a_outMoveDir  = Math::Vector3(a_patrol.wanderDir);
				a_outThrottle = a_patrol.patrolThrottle;
			}
		}
	}

	void EnemyMoveIntentSystem::Init(Engine::ECS::World& a_world)
	{
		// 自分のチャンクの値だけを書く(ターゲットは RefData で読むだけ)ので、ワーカーで回す。
		// 徘徊の向きに使う Math::Random はスレッドごとにエンジンを持つので、ジョブから引いてよい
		a_world.ActiveTask<const Component::TargetEntityComponent, Component::PatrolComponent, const Component::LocalTransformComponent, Component::MoveIntentComponent>(
			Engine::ECS::ESystemPhase::PreUpdate,
			"EnemyMoveIntentSystem",
			[](
				Engine::ECS::Chunk*      /*a_pChunk*/,
				uint32_t                          a_count,
				const Engine::ECS::SystemContext& a_ctx,
				const Component::TargetEntityComponent*      a_targetArray,
				Component::PatrolComponent*                  a_patrolArray,
				const Component::LocalTransformComponent*    a_trsArray,
				Component::MoveIntentComponent*              a_intentArray
			)
			{
				for (size_t _i = 0; _i < a_count; ++_i)
				{
					const Component::TargetEntityComponent& _target = a_targetArray[_i];
					Component::PatrolComponent&             _patrol = a_patrolArray[_i];
					const Component::LocalTransformComponent& _trs  = a_trsArray[_i];
					Component::MoveIntentComponent&         _intent = a_intentArray[_i];

					Math::Vector3 _moveDir = {};	// 世界・水平・単位
					float         _throttle = 0.0f;	// 0..1

					if (_target.isFind)
					{
						//----------------------------------------------------
						// 追跡: プレイヤー方向へ。近づきすぎたら止まる
						//----------------------------------------------------
						ChaseTarget(a_ctx, _target, _trs, _patrol, _moveDir, _throttle);
					}
					else
					{
						//----------------------------------------------------
						// 見失った瞬間(発見 → 未発見)に探索を開始する
						//----------------------------------------------------
						if (_patrol.wasFind)
						{
							_patrol.lostPhase = Component::ELostPhase::MoveTo;
							_patrol.lostTimer = 0.0f;
						}

						if (_patrol.lostPhase == Component::ELostPhase::MoveTo)
						{
							//------------------------------------------------
							// 最後に見た地点へ向かう
							//------------------------------------------------
							MoveToLastSeen(_trs, _patrol, a_ctx.dt, _moveDir, _throttle);
						}
						else if (_patrol.lostPhase == Component::ELostPhase::LookAround)
						{
							//------------------------------------------------
							// その場で見渡す(旋回は LookAroundSystem が行う)
							//------------------------------------------------
							LookAroundInPlace(_patrol, a_ctx.dt);
						}
						else
						{
							//------------------------------------------------
							// 徘徊: 「ランダム方向へ歩く → 立ち止まって首を振る」の繰り返し
							// (首を振る旋回自体は LookAroundSystem が行う)
							//------------------------------------------------
							Wander(_trs, _patrol, a_ctx.dt, _moveDir, _throttle);
						}
					}

					// 次フレームで「見失った瞬間」を拾うために今回の結果を覚えておく
					_patrol.wasFind = _target.isFind;

					// 世界空間の水平方向 × throttle を MoveIntent へ
					_intent.value.x = _moveDir.x * _throttle;
					_intent.value.y = 0.0f;
					_intent.value.z = _moveDir.z * _throttle;
				}
			}
		).OnWorker()
		// 絞り込みに使わない読み : ターゲットの位置を RefData で読む
		.Reads<Component::WorldMatrixComponent>();
	}
}
