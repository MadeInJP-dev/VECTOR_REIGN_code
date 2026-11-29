#include "CameraDeadZoneSystem.h"

#include "Engine/ECS/World/World.h"

#include "Application/Components/Camera/FollowTargetComponent.h"
#include "Application/Components/Camera/TPSFollowComponent.h"
#include "Application/Components/Camera/TPSCameraStateComponent.h"
#include "Application/Components/Camera/CameraParamComponent.h"
#include "Application/Components/Camera/CameraFramingComponent.h"
#include "Application/Components/Transform/LocalTransformComponent.h"

#include "Application/Systems/Camera/CameraDamp.h"

#include "Engine/Graphics/DebugDraw/DebugDraw.h"
#include "Engine/Common/ColorConstants.h"

namespace App::System
{
	//==========================================================================================
	// CameraDeadZoneSystem
	//
	// 自機が画面のデッドゾーンの中に居る間はカメラを動かさず、
	// 出たぶんだけカメラ空間で平行移動させて枠の内側へ押し戻す。
	// 向きは触らないので、追従中も照準はブレない。
	//
	// 枠の中心は画面の中心ではなく、構図オフセット(CameraFocusTargetComponent::offsetPos)で
	// 決まる自機の既定の位置。画面の中心に置くと、構図で寄せた側の縁に自機が張り付き、
	// 反対側だけ遊びが大きくなって、端に着いたところで急に追従が始まる。
	// 画面の外へ出さない判定(screenHalf)だけは画面の中心から測る。
	//
	// 結果はピボットの自機からのずれ(TPSCameraStateComponent::currentFramingOffset)として
	// カメラ空間で持ち、その後に回る TPSCameraFollowSystem が今のフレームの向きでワールドへ戻す。
	// ずれをワールドで持つと、視点を回したときに横や縦のずれが前後のずれに化け、
	// 前後の許容(depthTolerance)の内側に残ってカメラが近づいてしまう。
	// 枠の判定は前のフレームの向き・構図・引きで行う(カメラの位置より先に決める必要があるため)。
	//
	// 枠と奥行きの寄せは指数減衰なので、速く動くと速さに比例して遅れる。
	// そこで、画面の外(screenHalf)へ出る分と、カメラへ minCameraDistance より近づく分だけは
	// 減衰を待たずにそのフレームで打ち消す(後ろへブースト・チャージしてもカメラを追い越さない)。
	//
	// デバッグ描画(線を積む設定 drawWire が on のとき)では、枠を自機の奥行きの面に四角で出す。
	// 描画に使うカメラから描くので、カメラの位置が決まった後(TPSCameraCollisionSystem の後)に回す。
	//==========================================================================================
	namespace
	{
		// 自機の奥行き(m)がこれ以下なら、カメラの前に居ないとみなす
		constexpr float MIN_FRONT_DEPTH = 0.001f;
		// 画角の半分の tan がこれ以下なら、NDC へ直せないとみなす
		constexpr float MIN_HALF_FOV_TAN = 0.000001f;
		// アスペクト比の下限(0 で割らないため)
		constexpr float MIN_ASPECT_RATIO = 0.0001f;

		// ピボットからカメラまでの距離(符号付き)
		float CalcDistanceToCamera(const Component::TPSFollowComponent& a_followParam, const Component::TPSCameraStateComponent& a_stat)
		{
			const float _distanceSign = (a_followParam.offset.z < 0.0f) ? -1.0f : 1.0f;
			return a_followParam.offset.z + _distanceSign * a_stat.currentPullBack;
		}



		// 自機をカメラ空間と画面(NDC)へ落とした結果
		struct TargetProjection
		{
			Math::Vector3 targetCam = {};		// カメラ原点から見た自機(カメラ空間)
			Math::Vector2 ndc = { 0.0f, 0.0f };
			Math::Vector2 restNdc = { 0.0f, 0.0f };	// 構図どおりの位置(デッドゾーンの中心)。自機と同じ奥行きで求める
			float tanX = 0.0f;					// 画角の半分の tan
			float tanY = 0.0f;
			bool isFront = false;				// 自機がカメラの前に居て、NDC を求められたか
		};

		//======================================================================================
		// 画面のどこに映っているかを求める
		//
		// カメラは pivot から見て「構図オフセット + 後方へ距離」の位置にある。
		// 自機(=goalPivot)をカメラ空間へ落とせば、割り算だけで NDC が出る。
		// z が手前(0以下)のときは計算できないので isFront を下ろす
		//======================================================================================
		TargetProjection ProjectTarget(
			const Component::CameraParamComponent& a_camParam,
			const Component::TPSCameraStateComponent& a_stat,
			const Math::Vector3& a_goalPivot,
			float a_distanceToCamera)
		{
			TargetProjection _proj = {};

			// ワールド空間のピボット位置の位置をカメラ空間へ変換
			_proj.targetCam = Math::Vector3::Transform(a_goalPivot - a_stat.currentGoalPos, a_stat.currentOrbit.Conjugate());

			// カメラ自身のずれ(構図オフセットと引き)を引いて、カメラ原点基準にする
			_proj.targetCam -= a_stat.currentLookAtPos;
			_proj.targetCam.z -= a_distanceToCamera;

			// 画角から NDC へ
			_proj.tanY = std::tan(DirectX::XMConvertToRadians(a_camParam.GetFovY()) * 0.5f);
			_proj.tanX = _proj.tanY * std::max(a_camParam.aspectRatio, MIN_ASPECT_RATIO);

			_proj.isFront = (_proj.targetCam.z > MIN_FRONT_DEPTH) && (_proj.tanX > MIN_HALF_FOV_TAN) && (_proj.tanY > MIN_HALF_FOV_TAN);
			if (_proj.isFront)
			{
				_proj.ndc.x = (_proj.targetCam.x / _proj.targetCam.z) / _proj.tanX;
				_proj.ndc.y = (_proj.targetCam.y / _proj.targetCam.z) / _proj.tanY;

				// 構図どおりの位置 : ピボットが自機に重なっていれば(ずれ 0)、自機はカメラ空間で
				// (-構図オフセット.x, -構図オフセット.y) に映る。奥行きは今の自機に合わせる
				_proj.restNdc.x = (-a_stat.currentLookAtPos.x / _proj.targetCam.z) / _proj.tanX;
				_proj.restNdc.y = (-a_stat.currentLookAtPos.y / _proj.targetCam.z) / _proj.tanY;
			}
			return _proj;
		}

		// 1軸ぶん : 中心 a_center・半径 a_half の枠からはみ出した NDC を、カメラ空間の距離に直す。はみ出していなければ 0
		float OverflowAxis(float a_ndc, float a_center, float a_half, float a_tan, float a_depth, bool& a_refIsOutside)
		{
			const float _diff = a_ndc - a_center;
			if (_diff > a_half)
			{
				a_refIsOutside = true;
				return (_diff - a_half) * a_tan * a_depth;
			}
			if (_diff < -a_half)
			{
				a_refIsOutside = true;
				return (_diff + a_half) * a_tan * a_depth;
			}
			return 0.0f;
		}

		// 中心 a_center・半径 a_half の枠からはみ出したぶんを、カメラ空間の移動量(x, y)に直す。カメラの前に居るときだけ使う
		Math::Vector3 CalcOverflow(const TargetProjection& a_proj, const Math::Vector2& a_center, const Math::Vector2& a_half, bool& a_refIsOutside)
		{
			Math::Vector3 _push = {};
			_push.x = OverflowAxis(a_proj.ndc.x, a_center.x, a_half.x, a_proj.tanX, a_proj.targetCam.z, a_refIsOutside);
			_push.y = OverflowAxis(a_proj.ndc.y, a_center.y, a_half.y, a_proj.tanY, a_proj.targetCam.z, a_refIsOutside);
			return _push;
		}

		// 1軸ぶん : スクリーン領域を超えているなら、最低限必要な追従量を保証する
		float KeepInsideScreen(float a_push, float a_limit)
		{
			if (a_limit > 0.0f) return std::max(a_push, a_limit);
			if (a_limit < 0.0f) return std::min(a_push, a_limit);
			return a_push;
		}

		// 自機が画面の枠から出たぶんだけ、ピボットを押し戻す
		void PushPivot(
			const Component::CameraParamComponent& a_camParam,
			const Component::TPSFollowComponent& a_followParam,
			const Math::Vector3& a_goalPivot,
			float a_dt,
			Component::TPSCameraStateComponent& a_ioStat,
			const Component::CameraFramingComponent& a_framing)
		{
			const Math::Quaternion _orbit = a_ioStat.currentOrbit;

			// ピボットからカメラまでの距離(符号付き)
			const float _distanceToCamera = CalcDistanceToCamera(a_followParam, a_ioStat);

			const TargetProjection _proj = ProjectTarget(a_camParam, a_ioStat, a_goalPivot, _distanceToCamera);
			const Math::Vector3& _targetCam = _proj.targetCam;

			// ---- 枠からはみ出したぶんを、カメラ空間の移動量に直す ----
			Math::Vector3 _pushCam = {};
			bool _isOutside = false;
			if (_proj.isFront)
			{
				// デッドゾーンは構図どおりの位置を中心にする(画面の中心ではない)
				_pushCam = CalcOverflow(_proj, _proj.restNdc, a_framing.GetSafeHalfExtents(), _isOutside);
			}
			else
			{
				// 後ろに回り込まれた。枠では直せないので水平だけ一気に合わせる
				_pushCam.x = _targetCam.x;
				_pushCam.y = _targetCam.y;
				_isOutside = true;
			}

			// ---- 奥行き ----
			// 画面の枠では前後を直せないので、離れ/寄りすぎだけ別に詰める
			const float _depthDiff = _targetCam.z - _distanceToCamera * -1.0f;
			const float _depthTol  = std::max(a_framing.depthTolerance, 0.0f);
			float _pushDepth = 0.0f;
			if (_depthDiff > _depthTol)       _pushDepth = _depthDiff - _depthTol;
			else if (_depthDiff < -_depthTol) _pushDepth = _depthDiff + _depthTol;

			// ---- 実際に寄せる ----
			const float _tXY = Camera::DampFactor(a_framing.followRate, a_dt);
			const float _tZ  = Camera::DampFactor(a_framing.depthFollowRate, a_dt);

			const Math::Vector3 _camRight   = Math::Vector3::Transform(Math::Vector3::Right(), _orbit);
			const Math::Vector3 _camUp      = Math::Vector3::Transform(Math::Vector3::Up(), _orbit);
			const Math::Vector3 _camForward = Math::Vector3::Transform(Math::Vector3::Forward(), _orbit);

			Math::Vector3 _push = _pushCam * _tXY;

			// スクリーン領域から出さないようにする : 出ている軸だけ、そのフレームで打ち消す
			if (_proj.isFront)
			{
				bool _isOutsideScreen = false;
				// こちらは画面そのものの範囲なので、画面の中心から測る
				const Math::Vector3 _limitPushCam = CalcOverflow(_proj, Math::Vector2(0.0f, 0.0f), a_framing.GetScreenHalfExtents(), _isOutsideScreen);
				_push.x = KeepInsideScreen(_push.x, _limitPushCam.x);
				_push.y = KeepInsideScreen(_push.y, _limitPushCam.y);
			}

			// 奥行きの下限 : 自機がカメラへ minCameraDistance より近づく分は、そのフレームで下げる。
			// ピボットを前へ d 動かすと自機の奥行きは d 減るので、動かせるのは (奥行き − 下限) まで。
			// 後ろへ回り込まれた(奥行きが 0 以下)ときもここで戻す
			float _depthPush = _pushDepth * _tZ;
			if (a_framing.minCameraDistance > 0.0f)
			{
				const float _depthLimit = _targetCam.z - a_framing.minCameraDistance;
				if (_depthLimit < 0.0f)
				{
					_depthPush = std::min(_depthPush, _depthLimit);
				}
			}

			// 最終的なピボット位置を求める
			Math::Vector3 _pivot = a_ioStat.currentGoalPos;
			_pivot += _camForward * _depthPush;
			_pivot += _camRight * _push.x;
			_pivot += _camUp * _push.y;

			// 離れすぎたら枠を無視して一気に寄せる(テレポート対策)
			if (a_framing.snapDistance > 0.0f &&
				(a_goalPivot - _pivot).Length() > a_framing.snapDistance)
			{
				_pivot = a_goalPivot;
			}

			a_ioStat.currentGoalPos = _pivot;

			// ずれはカメラ空間で覚える。TPSCameraFollowSystem が今のフレームの向きでワールドへ戻すので、
			// 視点を回しても自機の映る位置とカメラとの距離が変わらない
			a_ioStat.currentFramingOffset = Math::Vector3::Transform(_pivot - a_goalPivot, _orbit.Conjugate());

			// 確認用に結果を残す
			a_ioStat.currentNdc = _proj.ndc;
			a_ioStat.isOutside  = _isOutside;
		}

		// デッドゾーンの枠を、自機の奥行きの面に四角で描く
		// カメラの正面に垂直な面の上の長方形は、画面ではそのまま長方形に映る。
		// 枠の NDC の半径を自機の奥行きで距離に直して置くので、画面では枠そのものに見える。
		// 枠の外に出ているときは赤、中に居るときは黄色。自機の位置には十字を出す
		void DrawDeadZone(
			Engine::Graphics::DebugDraw& a_debugDraw,
			const Component::CameraParamComponent& a_camParam,
			const Component::CameraFramingComponent& a_framing,
			const Component::TPSCameraStateComponent& a_stat,
			const Component::LocalTransformComponent& a_camTrs,
			const Math::Vector3& a_goalPivot)
		{
			constexpr Math::Color INSIDE_COLOR = { 1.0f, 0.85f, 0.0f, 1.0f };
			const Math::Color _frameColor = a_stat.isOutside ? Engine::Color::RED : INSIDE_COLOR;

			const Math::Vector3 _camPos = Math::Vector3(a_camTrs.pos);
			const Math::Quaternion _camRot = Math::Quaternion(a_camTrs.quat);
			const Math::Vector3 _camRight   = Math::Vector3::Transform(Math::Vector3::Right(), _camRot);
			const Math::Vector3 _camUp      = Math::Vector3::Transform(Math::Vector3::Up(), _camRot);
			const Math::Vector3 _camForward = Math::Vector3::Transform(Math::Vector3::Forward(), _camRot);

			// 自機の奥行き。近面より手前だと見えないので、少し奥へ置く
			const float _depth = std::max((a_goalPivot - _camPos).Dot(_camForward), a_camParam.nearZ + 0.5f);

			const float _tanY = std::tan(DirectX::XMConvertToRadians(a_camParam.GetFovY()) * 0.5f);
			const float _tanX = _tanY * std::max(a_camParam.aspectRatio, MIN_ASPECT_RATIO);
			const Math::Vector2 _half = a_framing.GetSafeHalfExtents();

			// 枠の中心は構図どおりの位置(判定と同じ)。カメラは構図オフセットぶんずれているので、
			// 自機の奥行きの面で、その逆へ同じ距離だけ戻した点になる
			const Math::Vector3 _center = _camPos + _camForward * _depth
				- _camRight * a_stat.currentLookAtPos.x
				- _camUp * a_stat.currentLookAtPos.y;
			const Math::Vector3 _right  = _camRight * (_half.x * _tanX * _depth);
			const Math::Vector3 _up     = _camUp * (_half.y * _tanY * _depth);

			const Math::Vector3 _lt = _center - _right + _up;
			const Math::Vector3 _rt = _center + _right + _up;
			const Math::Vector3 _rb = _center + _right - _up;
			const Math::Vector3 _lb = _center - _right - _up;
			a_debugDraw.DrawLine(_lt, _rt, _frameColor);
			a_debugDraw.DrawLine(_rt, _rb, _frameColor);
			a_debugDraw.DrawLine(_rb, _lb, _frameColor);
			a_debugDraw.DrawLine(_lb, _lt, _frameColor);

			// 自機の位置(枠の判定に使う点)
			const float _crossSize = _depth * 0.02f;
			a_debugDraw.DrawLine(a_goalPivot - _camRight * _crossSize, a_goalPivot + _camRight * _crossSize, _frameColor);
			a_debugDraw.DrawLine(a_goalPivot - _camUp * _crossSize, a_goalPivot + _camUp * _crossSize, _frameColor);
		}
	}

	void CameraDeadZoneSystem::Init(Engine::ECS::World& a_world)
	{
		a_world.ActiveEachTask<const Component::FollowTargetComponent, const Component::TPSFollowComponent, const Component::CameraParamComponent, Component::TPSCameraStateComponent, const Component::CameraFramingComponent>(
			Engine::ECS::ESystemPhase::Camera,
			"CameraDeadZoneSystem",
			[](
				Engine::ECS::Entity /*a_self*/,
				const Engine::ECS::SystemContext& a_ctx,
				const Component::FollowTargetComponent& a_followComp,
				const Component::TPSFollowComponent& a_followParam,
				const Component::CameraParamComponent& a_camParam,
				Component::TPSCameraStateComponent& a_stat,
				const Component::CameraFramingComponent& a_framing
			)
			{
				// 最初のフレームは TPSCameraFollowSystem が目標へ合わせるので、そこから動かし始める
				if (!a_stat.isInitialized) return;

				if (!a_ctx.pWorld->HasComponent<Component::LocalTransformComponent>(a_followComp.target)) return;
				const auto* _pTargetTrs = a_ctx.pWorld->RefData<Component::LocalTransformComponent>(a_followComp.target);
				if (!_pTargetTrs) return;

				const Math::Vector3 _goalPivot = Math::Vector3(_pTargetTrs->pos) + Math::Vector3::Up() * a_followParam.offset.y;

				PushPivot(a_camParam, a_followParam, _goalPivot, a_ctx.dt, a_stat, a_framing);
			}
		)
		// 絞り込みに使わない読み : 追従先の位置
		.Reads<Component::LocalTransformComponent>()
		// 順序 : 動かしたピボットから TPSCameraFollowSystem がカメラの位置を作る
		// (追従のシステムの書くものも読むので、読み書きだけだとこちらが後ろに回る)
		.Before("TPSCameraFollowSystem");

		//--------------------------------------------------------------------------
		// デバッグ描画 : 枠を描画に使うカメラから描く
		//--------------------------------------------------------------------------
		a_world.ActiveEachTask<const Component::FollowTargetComponent, const Component::TPSFollowComponent, const Component::CameraParamComponent, const Component::TPSCameraStateComponent, const Component::CameraFramingComponent, const Component::LocalTransformComponent>(
			Engine::ECS::ESystemPhase::Camera,
			"CameraDeadZoneDebugDraw",
			[](
				Engine::ECS::Entity /*a_self*/,
				const Engine::ECS::SystemContext& a_ctx,
				const Component::FollowTargetComponent& a_followComp,
				const Component::TPSFollowComponent& a_followParam,
				const Component::CameraParamComponent& a_camParam,
				const Component::TPSCameraStateComponent& a_stat,
				const Component::CameraFramingComponent& a_framing,
				const Component::LocalTransformComponent& a_camTrs
			)
			{
				Engine::Graphics::DebugDraw* _pDebugDraw = a_ctx.pServices ? a_ctx.pServices->pDebugDraw : nullptr;
				if (!_pDebugDraw || !_pDebugDraw->IsEnabled()) return;
				if (!a_stat.isInitialized) return;

				if (!a_ctx.pWorld->HasComponent<Component::LocalTransformComponent>(a_followComp.target)) return;
				const auto* _pTargetTrs = a_ctx.pWorld->RefData<Component::LocalTransformComponent>(a_followComp.target);
				if (!_pTargetTrs) return;

				const Math::Vector3 _goalPivot = Math::Vector3(_pTargetTrs->pos) + Math::Vector3::Up() * a_followParam.offset.y;

				DrawDeadZone(*_pDebugDraw, a_camParam, a_framing, a_stat, a_camTrs, _goalPivot);
			}
		)
		// 絞り込みに使わない読み : 追従先の位置
		.Reads<Component::LocalTransformComponent>()
		// 順序 : カメラの位置が決まった後に描く(どちらも LocalTransform に触るので明示する)
		.After("TPSCameraCollisionSystem");
	}
}
