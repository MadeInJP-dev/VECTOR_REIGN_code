#include "AimTargetSystem.h"

#include "Engine/ECS/World/World.h"

#include "Application/Components/Camera/CameraTag.h"
#include "Application/Components/Camera/FollowTargetComponent.h"
#include "Application/Components/Camera/TPSCameraStateComponent.h"
#include "Application/Components/Transform/LocalTransformComponent.h"
#include "Application/Components/Combat/AimConfigComponent.h"
#include "Application/Components/Combat/LockOnTargetComponent.h"

#include "Application/WorldResource/SingletonEntityResource.h"

#include "Engine/MainEngine.h"
#include "Engine/Physics/PhysicsWorld.h"

#include "Engine/Graphics/DebugDraw/DebugDraw.h"
#include "Engine/Common/Color.h"

namespace App::System
{
	//==========================================================================================
	// AimTargetSystem
	//
	// アクティブカメラの正面へレイを撃ち、その着弾点を
	// 「カメラがフォーカスしている対象」の AimResultComponent へ書き込む。
	// 銃はこの狙点へ向けて弾を飛ばす(WeaponMuzzleSystem)。
	//
	// ・Camera フェーズに置く理由
	//     TPSCameraFollowSystem がカメラ姿勢を確定させた後に撃たないと、1フレーム前の向きで狙うことになる。
	//     また動くボディの位置は Update フェーズ(SyncPhysicsBodySystem)で合わせ済みなので、
	//     このフェーズなら静的地形も動く敵も両方拾える。
	//   → 狙点が銃に届くのは次フレームの PreUpdate(AttachmentDispatchSystem)。
	//
	// ・書き込み先はフォーカス対象エンティティなので、クエリ外への RefData 書き込みになる。
	//   AttachmentDispatchSystem と同じやり方で、同フェーズに読み手がいないことが前提。
	//
	// ・撃つのはメインカメラの1台だけ。どれかは CameraStartSystem が決めて
	//   SingletonEntityResource.mainCamera に置いてあるので、ここでは引くだけにする。
	//   カスタムタスクにしているのは、クエリを回さず1体だけ引く形になったため。
	//   ReadList に LocalTransformComponent を挙げているのは
	//   「カメラの姿勢を書く TPSCameraFollowSystem より後ろに並ぶ」ための依存で、
	//   これが無いと1フレーム前の向きで狙うことになる。
	//   TPSCameraState(フォーカス点)と LockOnTarget(ロック相手)も実際に読むので挙げてある。
	// ・書き込むのはフォーカス対象の AimResultComponent。
	//   RefData 越しでも書き込みには違いないので WriteList に挙げる
	//   (挙げないと、同じフェーズに読み手や書き手が来たときに実行順も待ち合わせも付かない)。
	//==========================================================================================
	namespace
	{
		// ロック相手までの長さの二乗がこれ以下なら、向きが決まらないとみなす
		constexpr float MIN_LOCK_LENGTH_SQ = 0.000001f;
		// カメラ正面の長さの二乗がこれ以下なら、向きが決まらないとみなす
		constexpr float MIN_FORWARD_LENGTH_SQ = 0.00000001f;

		/// <summary>
		/// レイの始点までの距離を、カメラが見ている点から決める
		/// </summary>
		float CalcRayStartDistance(
	const Engine::ECS::SystemContext& a_ctx,
	Engine::ECS::Entity a_self,
	const Component::LocalTransformComponent& a_trs,
	const Component::AimConfigComponent& a_config,
	const Math::Vector3& a_fwd)
		{
			//============================================================
			// レイの始点
			//------------------------------------------------------------
			// カメラ位置から撃つと、カメラと自機の間にある自機の武器やブースターを拾う。
			// これらは自機とは別エンティティなので Raycast の myID では除外できず、
			// 狙点が自機の手前(＝銃口より後ろ)に来て、弾がカメラへ向かって飛んでしまう。
			//
			// そこで「カメラが実際に見ている点(フォーカス点)」をカメラ前方軸へ射影し、
			// そこから startOffset だけ先を始点にする。
			// これならカメラ距離を変えても自動で追従する。
			//============================================================
			// フォーカス点は TPSCameraFollowSystem が解決済みの値をそのまま使う。
			// offsetPos はカメラ空間(オービット基準)なので、ここで
			// ワールド座標へ組み直すとオービットの式を二重に持つことになり、
			// 片方だけ直したときに静かにズレる。
			//
			// TPSCameraFollowSystem はカメラの LocalTransform を書き、こちらはそれを読むので
			// RAW 依存でこのシステムが後になる = 同フレームの値が入っている。
			// TPS 以外のカメラなど、状態が無い場合はフォーカス点を諦めて
			// startOffset だけで撃つ(従来通り)。
			float _startDist = a_config.startOffset;
			if (a_ctx.pWorld->HasComponent<Component::TPSCameraStateComponent>(a_self))
			{
				if (const auto* _pState = a_ctx.pWorld->RefData<Component::TPSCameraStateComponent>(a_self))
				{
					if (_pState->isInitialized)
					{
						// カメラ前方軸への射影 = カメラからフォーカス点までの前方距離
						float _proj =
							(Math::Vector3(_pState->lookAtPosWorld) - Math::Vector3(a_trs.pos)).Dot(a_fwd);
						_startDist = std::max(_proj, 0.0f) + a_config.startOffset;
					}
				}
			}

			return _startDist;
		}

		/// <summary>
		/// レイを撃って狙点を確定する。当たったら true を返す
		/// </summary>
		bool CastAimRay(
	const Engine::Physics::PhysicsWorld& a_physicsWorld,
	const Math::Ray& a_info,
	Engine::ECS::Entity a_target,
	const Math::Vector3& a_fwd,
	Component::AimResultComponent* a_pAim)
		{
			//============================================================
			// レイ発射
			//------------------------------------------------------------
			// フォーカス対象自身は myID で除外する。
			//============================================================
			// 静的・動くもの(敵・弾・ボイド)のどれにも当たる。全レイヤー
			Engine::Physics::RayHit _hit = {};
			bool _isHit = false;
			{
				ENGINE_PROFILE_SCOPE("Physics_AimRay");
				_isHit = a_physicsWorld.CastRay(a_info, Engine::Physics::QUERY_ALL_LAYERS, a_target, _hit);
			}

			//============================================================
			// 狙点の確定
			//------------------------------------------------------------
			// 当たらなかった場合も「最大距離の点」を入れておく。
			// こうしておけば銃側は常に狙点へ撃つだけでよい(空撃ちの分岐が要らない)。
			//============================================================
			if (_isHit)
			{
				a_pAim->pos			= _hit.position;
				a_pAim->hitEntity	= _hit.entity;
			}
			else
			{
				a_pAim->pos			= Math::Vector3(a_info.origin) + a_fwd * a_info.maxDistance;
				a_pAim->hitEntity	= Engine::ECS::Limits::INVALID_ENTITY;
			}
			a_pAim->dir		= a_fwd;		// 狙いの向き。銃側で基準軸として使う
			a_pAim->isHit	= _isHit;
			a_pAim->isValid	= true;

			return _isHit;
		}

		/// <summary>
		/// ロック中はロック相手を狙点にする。ロック相手へ向けたら true を返す
		/// </summary>
		bool ApplyLockAim(
	const Engine::ECS::SystemContext& a_ctx,
	Engine::ECS::Entity a_target,
	const Math::Vector3& a_origin,
	Component::AimResultComponent* a_pAim)
		{
			//============================================================
			// ロック中はロック相手を狙点にする
			//------------------------------------------------------------
			// レイはカメラ前方＝レティクルの下を狙うので、
			// 「レティクルには入っているが枠の中心からは少しずれている」相手には
			// 当たらない。さらにカメラの前方は構図のオフセット
			// (CameraFocusTargetComponent.offsetPos.x)ぶん横へ振れているため、
			// 空振りしたときの狙点は自機から見て常に同じ側へ寄る。
			// 体はロック相手を向く(LockOnRotationSystem)ので、狙点だけ
			// カメラ前方のままだと見た目と弾道がずれてしまう。
			//
			// ロック結果は PostUpdate(LockOnTargetSystem)が書くので1フレーム前だが、
			// 狙点はもともと次フレームに銃へ配られるので差は出ない。
			//============================================================
			bool _isLockAim = false;
			if (a_ctx.pWorld->HasComponent<Component::LockOnTargetComponent>(a_target))
			{
				if (const auto* _pLockOn = a_ctx.pWorld->RefData<Component::LockOnTargetComponent>(a_target))
				{
					if (_pLockOn->IsLocked())
					{
						Math::Vector3 _toLock =
							Math::Vector3(_pLockOn->lockedPos) - Math::Vector3(a_origin);

						// 長さのチェックは NaN も弾ける形で書くこと
						float _toLockLenSq = _toLock.LengthSquared();
						if (_toLockLenSq > MIN_LOCK_LENGTH_SQ)
						{
							a_pAim->pos       = _pLockOn->lockedPos;
							a_pAim->dir       = _toLock / std::sqrt(_toLockLenSq);
							a_pAim->hitEntity = _pLockOn->lockedEntity;
							a_pAim->isHit     = true;
							_isLockAim       = true;
						}
					}
				}
			}

			return _isLockAim;
		}

		/// <summary>
		/// 狙いのレイをデバッグ表示する
		/// </summary>
		void DrawAimDebug(
	const Engine::ECS::SystemContext& a_ctx,
	const Math::Ray& a_info,
	const Component::AimResultComponent* a_pAim,
	bool a_isHit,
	bool a_isLockAim)
		{
			// デバッグ表示(赤=ロック狙点, 青=ヒット, 白=空振り)
			if (a_isLockAim)
			{
				a_ctx.pServices->pDebugDraw->DrawLine(
					a_info.origin, Math::Vector3(a_pAim->pos), Engine::Color::RED);
			}
			else
			{
				a_ctx.pServices->pDebugDraw->DrawRay(
					a_info.origin, a_info.direction, a_info.maxDistance, a_isHit,
					a_isHit ? Engine::Color::BLUE : Engine::Color::WHITE);
			}
		}
	}

	void AimTargetSystem::Init(Engine::ECS::World& a_world)
	{
		a_world.CustomTask(
			Engine::ECS::ESystemPhase::Camera,
			"AimTargetSystem",
			Engine::ECS::ReadList<Component::CameraTag, Component::FollowTargetComponent, Component::LocalTransformComponent,
				Component::TPSCameraStateComponent, Component::LockOnTargetComponent, Component::AimConfigComponent>{},
			Engine::ECS::WriteList<Component::AimResultComponent>{},
			[](const Engine::ECS::SystemContext& a_ctx)
			{
				if (!a_ctx.pWorld) return;
				if (!a_ctx.pWorld->HasResource<WorldResource::SingletonEntityResource>()) return;

				const auto& _singleton = a_ctx.pWorld->GetResource<WorldResource::SingletonEntityResource>();

				const Engine::ECS::Entity _self = _singleton.mainCamera;
				if (_self == Engine::ECS::Limits::INVALID_ENTITY) return;
				if (!a_ctx.pWorld->IsAliveEntity(_self)) return;

				// 追従先を持たないカメラ(固定カメラなど)は狙点を作らない
				if (!a_ctx.pWorld->HasComponent<Component::FollowTargetComponent>(_self))		return;
				if (!a_ctx.pWorld->HasComponent<Component::LocalTransformComponent>(_self))	return;

				const auto* _pFollow	= a_ctx.pWorld->RefData<Component::FollowTargetComponent>(_self);
				const auto* _pTrs		= a_ctx.pWorld->RefData<Component::LocalTransformComponent>(_self);
				if (!_pFollow || !_pTrs) return;

				const auto& _physicsWorld = a_ctx.pWorld->GetResource<Engine::Physics::PhysicsWorld>();

				const Component::FollowTargetComponent&	_followComp = *_pFollow;
				const Component::LocalTransformComponent&	_trsComp	= *_pTrs;

				//============================================================
				// フォーカス対象の狙点コンポーネントを取得
				//============================================================
				Engine::ECS::Entity _target = _followComp.target;
				if (_target == Engine::ECS::Limits::INVALID_ENTITY) return;
				if (!a_ctx.pWorld->HasComponent<Component::AimResultComponent>(_target)) return;

				Component::AimResultComponent* _pAim = a_ctx.pWorld->RefData<Component::AimResultComponent>(_target);
				if (!_pAim) return;

				// レイの設定(持っていない相手は既定値で撃つ)
				const Component::AimConfigComponent* _pConfig = a_ctx.pWorld->RefData<Component::AimConfigComponent>(_target);
				const Component::AimConfigComponent _config = _pConfig ? *_pConfig : Component::AimConfigComponent{};

				//============================================================
				// カメラ正面
				//------------------------------------------------------------
				// このエンジンは左手系で、ローカル +Z が前方(WorldMatrix の _31.._33 と同じ軸)。
				// SimpleMath の Vector3::Forward は (0,0,-1) で逆を向くため使わない。
				//============================================================
				Math::Vector3 _fwd = Math::Vector3::Transform(
					Math::Vector3(0.0f, 0.0f, 1.0f),
					Math::Quaternion(_trsComp.quat)
				);

				// 長さのチェックは NaN も弾ける形で書くこと。
				// (NaN は比較が常に false になるので「_lenSq < 閾値 なら continue」だけだと素通りし、
				//  正規化しても NaN のまま Raycast へ流れて XMVector3IsUnit のアサートで落ちる)
				float _fwdLenSq = _fwd.LengthSquared();
				if (!(_fwdLenSq > MIN_FORWARD_LENGTH_SQ)) return;
				_fwd /= std::sqrt(_fwdLenSq);

				const float _startDist = CalcRayStartDistance(a_ctx, _self, _trsComp, _config, _fwd);

				Math::Ray _info;
				_info.origin		= Math::Vector3(_trsComp.pos) + _fwd * _startDist;
				_info.direction		= _fwd;
				_info.maxDistance	= _config.maxDistance;

				const bool _isHit = CastAimRay(_physicsWorld, _info, _target, _fwd, _pAim);

				const bool _isLockAim = ApplyLockAim(a_ctx, _target, _info.origin, _pAim);

				DrawAimDebug(a_ctx, _info, _pAim, _isHit, _isLockAim);
			}
		)
		// 物理空間へレイを撃つ
		.ReadsResource<Engine::Physics::PhysicsWorld>()
		.ReadsResource<WorldResource::SingletonEntityResource>();
	}
}
