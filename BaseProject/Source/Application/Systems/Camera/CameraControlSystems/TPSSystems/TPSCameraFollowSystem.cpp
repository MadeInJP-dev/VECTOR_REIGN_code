#include "TPSCameraFollowSystem.h"

#include "Engine/ECS/World/World.h"

#include "Application/Components/Camera/FollowTargetComponent.h"
#include "Application/Components/Camera/TPSFollowComponent.h"
#include "Application/Components/Camera/TPSCameraStateComponent.h"
#include "Application/Components/Camera/CameraFocusTargetComponent.h"
#include "Application/Components/Camera/CameraFramingComponent.h"
#include "Application/Components/Camera/CameraSpeedResponseComponent.h"
#include "Application/Components/Camera/CameraFovResponseComponent.h"
#include "Application/Components/Transform/LocalTransformComponent.h"
#include "Application/Components/Movement/LookAngleComponent.h"
#include "Application/Components/Movement/DesiredVelocityComponent.h"
#include "Application/Components/Movement/ActualVelocityComponent.h"

#include "Application/Systems/Camera/CameraDamp.h"

namespace App::System
{
	//==========================================================================================
	// TPSCameraFollowSystem
	//
	// ターゲット(自機)を追いかけるTPSカメラの向きと位置を作る。
	//
	//------------------------------------------------------------------------------------------
	// 向きと位置を分けて考える
	//------------------------------------------------------------------------------------------
	// ・**向きは視点角(LookAngle)だけで決まる**。クランプ済みの Yaw/Pitch から作った
	//   オービット回転をそのままカメラの姿勢にする。
	//   注視点への LookAt では作らない。構図オフセットで横へずらした点を
	//   ワールドUpと一緒に LookAt へ渡すと、視線が真上に近づくほどヨーが暴れて
	//   「上を向くと左右にそれる」挙動になるため(2026-08-17 修正)。
	//   こうしておくとマウスの移動量と画面の回り方が常に 1 対 1 になり、
	//   自機がどう動いてもカメラが回らないので照準がブレない。
	//
	// ・**位置は自機を追いかける**。ただし毎フレーム貼り付くのではなく、
	//   自機が画面のデッドゾーン(CameraFramingComponent)から出たぶんだけ
	//   カメラを平行移動させて押し戻す。枠の中に居る間カメラは動かない(CameraDeadZoneSystem)。
	//
	// ・**注視点(CameraFocusTargetComponent::offsetPos)は既定の構図を決める**。
	//   カメラ空間でカメラ自身をずらす量として使い、自機が画面のどこに映るかを決める。
	//   +X なら自機は画面左へ、+Y なら画面下へ寄る(カメラが右上へずれるため)。
	//   デッドゾーンはこの既定位置を中心とした許容範囲になる。
	//
	// 補間はすべてフレームレート非依存の指数減衰で行う(Camera::DampFactor)。
	//
	//------------------------------------------------------------------------------------------
	// 速度レスポンス(スピード感)
	//------------------------------------------------------------------------------------------
	// ターゲットの実速度を 0..1(currentSpeed01)へ正規化して、speed × speedPullBack だけ
	// 後方へ引く(上限 maxPullBack)。画角も同じ値から TPSSystem が動かす。
	// どちらもカメラを回さないので照準には影響しない。
	//
	// 速さは目標速度(DesiredVelocityComponent)ではなく実速度(ActualVelocityComponent)を使う。
	// 目標速度は入力やブーストで 1 フレームで飛ぶので、そのまま使うと画角と引きが
	// 階段状に切り替わる。実速度なら加減速のカーブがそのままスピード感になる。
	//==========================================================================================
	namespace
	{
		// 全開とみなす速度(m/s)がこれ以下なら、速度レスポンスを止める
		constexpr float MIN_SPEED_REFERENCE = 0.0001f;
		// 回転の長さの二乗がこれ以下なら、まだ作られていないとみなす
		constexpr float MIN_ORBIT_LENGTH_SQ = 0.000001f;

		/// <summary>
		/// カメラ自身が持っていれば、そのコンポーネントを返す
		/// </summary>
		/// <returns>持っていなければ nullptr</returns>
		template<typename Comp>
		const Comp* FindOwnComponent(const Engine::ECS::SystemContext& a_ctx, Engine::ECS::Entity a_self)
		{
			return a_ctx.pWorld->HasComponent<Comp>(a_self) ? a_ctx.pWorld->RefData<Comp>(a_self) : nullptr;
		}

		/// <summary>
		/// ターゲットの回転を求める
		/// </summary>
		Math::Quaternion CalcGoalOrbit(const Component::LookAngleComponent* a_pLook)
		{
			// Yaw / Pitch は degree で保存されているのでラジアンへ変換する。
			// Vector3 版は (pitch, yaw, roll) 順で軸が入れ替わるため、スカラー版を明示的に使う
			Math::Quaternion _targetRot = Math::Quaternion::CreateFromYawPitchRoll(
				DirectX::XMConvertToRadians(a_pLook->Yaw),
				DirectX::XMConvertToRadians(-a_pLook->Pitch),
				0.0f
			);
			_targetRot.Normalize();

			return _targetRot;
		}

		/// <summary>
		/// ターゲットの移動量を返す
		/// </summary>
		Math::Vector3 CalcTargetSpeed(const Engine::ECS::SystemContext& a_ctx, Engine::ECS::Entity a_target)
		{
			Math::Vector3 _targetVel = {};

			// ターゲットが実速度をもっていればそちらを優先
			if (a_ctx.pWorld->HasComponent<Component::ActualVelocityComponent>(a_target))
			{
				if (const auto* _pMove = a_ctx.pWorld->RefData<Component::ActualVelocityComponent>(a_target))
				{
					_targetVel = Math::Vector3(_pMove->value);
				}
			}
			// なければ目標速度で代用
			else if (a_ctx.pWorld->HasComponent<Component::DesiredVelocityComponent>(a_target))
			{
				if (const auto* _pVel = a_ctx.pWorld->RefData<Component::DesiredVelocityComponent>(a_target))
				{
					_targetVel = Math::Vector3(_pVel->value);
				}
			}

			return _targetVel;
		}

		/// <summary>
		/// 追従対象データ
		/// </summary>
		struct TargetData
		{
			Math::Vector3 pos;					// 座標
			Math::Vector3 lookPosLocal;			// 注視点
			Math::Quaternion rotation;
			Math::Vector3 velocity;
		};

		/// <summary>
		/// 追従対象のデータを取得する
		/// </summary>
		/// <returns>取得に成功したか否か</returns>
		bool GetTargetData(
			const Engine::ECS::SystemContext& a_ctx,
			Engine::ECS::Entity a_target,
			TargetData& a_out
		)
		{
			a_out = {};

			// 追従対象が必須コンポーネントを持っているかどうか
			if (!a_ctx.pWorld->HasComponent<Component::LocalTransformComponent>(a_target)) return false;
			if (!a_ctx.pWorld->HasComponent<Component::LookAngleComponent>(a_target)) return false;
			if (!a_ctx.pWorld->HasComponent<Component::CameraFocusTargetComponent>(a_target)) return false;

			// コンポーネント取得
			const Component::LocalTransformComponent* _pTargetTransComp
				= a_ctx.pWorld->RefData<Component::LocalTransformComponent>(a_target);
			const Component::LookAngleComponent* _pTargetLookComp
				= a_ctx.pWorld->RefData<Component::LookAngleComponent>(a_target);
			const Component::CameraFocusTargetComponent* _pForcusTargetComp
				= a_ctx.pWorld->RefData<Component::CameraFocusTargetComponent>(a_target);

			if (!_pTargetTransComp || !_pTargetLookComp || !_pForcusTargetComp) return false;

			// ターゲットのデータを詰める
			a_out.pos = Math::Vector3(_pTargetTransComp->pos);				// 位置
			a_out.lookPosLocal = Math::Vector3(_pForcusTargetComp->offsetPos);	// 注視点
			a_out.rotation = CalcGoalOrbit(_pTargetLookComp);					// 回転
			a_out.velocity = CalcTargetSpeed(a_ctx, a_target);					// 純粋な速度

			return true;
		}

		/// <summary>
		/// このフレームでの追従目標地点
		/// </summary>
		struct CameraGoal
		{
			Math::Vector3 pos;				// 目標座標
			Math::Vector3 lookPosLocal;		// 目標注視点
			Math::Quaternion orbit;			// 目標回転
			float pullBack = 0.0f;			// スピード感を出すための下がる量
			float rawSpeed01 = 0.0f;		// 現在のスピード 0～1
		};

		/// <summary>
		/// ターゲットの速さをカメラ側のウェイトを含んで正規化する
		/// </summary>
		float CalcNormalizeTargetSpeed(const TargetData& a_targetData, const Component::CameraSpeedResponseComponent& a_speedResponse)
		{
			const float _vWeight = std::clamp(a_speedResponse.verticalSpeedWeight, 0.0f, 1.0f);
			const float _rawSpeed = Math::Vector3(
				a_targetData.velocity.x,
				a_targetData.velocity.y * _vWeight,		// 上下だけは重みをつけて重力落下時の揺れを抑える
				a_targetData.velocity.z).Length();

			// 正規化。speedReference が 0 以下なら速度レスポンスなし
			if (a_speedResponse.speedReference > MIN_SPEED_REFERENCE)
			{
				return std::clamp(_rawSpeed / a_speedResponse.speedReference, 0.0f, 1.0f);
			}
			return 0.0f;
		}

		/// <summary>
		/// このフレームでの追従目標地点を求める。カメラはこのゴールに向かって補間される
		/// </summary>
		CameraGoal CalcCameraGoal(
			const TargetData& a_targetData,
			const Component::TPSFollowComponent& a_followParam,
			const Component::CameraSpeedResponseComponent* a_pSpeedResponse,
			Component::TPSCameraStateComponent& a_stat,
			float a_dt
		)
		{
			CameraGoal _out = {};

			float _speedReference = 0.0f;
			if (a_pSpeedResponse)
			{
				// 追従対象のスピードを取得 : 0～1
				_out.rawSpeed01 = CalcNormalizeTargetSpeed(a_targetData, *a_pSpeedResponse);
				_speedReference = a_pSpeedResponse->speedReference;

				// 上下の速度は1フレームで跳ねるので、なましてから引きと画角へ配る
				a_stat.currentSpeed01 +=
					(_out.rawSpeed01 - a_stat.currentSpeed01)
					* Camera::DampFactor(a_pSpeedResponse->speedResponseRate, a_dt);
			}

			// カメラの目標値を入れる
			// 注視点のオフセットはカメラ空間で扱う(機体の姿勢で回すと、胴体の旋回のたびに構図が振られる)
			_out.pos = a_targetData.pos + Math::Vector3::Up() * a_followParam.offset.y;
			_out.lookPosLocal = a_targetData.lookPosLocal;
			_out.orbit = a_targetData.rotation;
			_out.pullBack = std::clamp(
				a_stat.currentSpeed01 * _speedReference * a_followParam.speedPullBack,
				0.0f,
				std::max(a_followParam.maxPullBack, 0.0f));

			return _out;
		}

		/// <summary>
		/// 初回は目標値をそのまま入れる(原点や保存時の座標からカメラが飛んでこないように)
		/// </summary>
		void SnapOnFirstFrame(
			const Component::CameraFovResponseComponent* a_pFovResponse,
			const CameraGoal& a_goal,
			Component::TPSCameraStateComponent& a_stat)
		{
			if (a_stat.isInitialized) return;

			a_stat.currentGoalPos		= a_goal.pos;
			a_stat.currentFramingOffset	= { 0.0f, 0.0f, 0.0f };
			a_stat.currentLookAtPos	= a_goal.lookPosLocal;
			a_stat.currentOrbit			= a_goal.orbit;
			a_stat.currentPullBack		= a_goal.pullBack;
			a_stat.currentSpeed01		= a_goal.rawSpeed01;
			a_stat.currentFovAdd		= a_pFovResponse ? a_pFovResponse->fovAddAtSpeed * a_goal.rawSpeed01 : 0.0f;
			a_stat.currentCollisionPull	= -1.0f;	// 地形の判定でその場の値へ合わせる
			a_stat.currentGroundLift	= 0.0f;
			a_stat.isInitialized		= true;
		}

		/// <summary>
		/// 引き量を追従させ、ピボットからカメラまでの距離(符号付き)を返す
		/// </summary>
		float UpdatePullBack(const Component::TPSFollowComponent& a_followParam, Component::TPSCameraStateComponent& a_stat, float a_goalPullBack, float a_dt)
		{
			// offset.z は「前方向にどれだけ進めるか」なので、後方から見る設定では負の値になる。
			// 引きは符号を合わせて足す(=さらに遠ざける)
			const float _distanceSign = (a_followParam.offset.z < 0.0f) ? -1.0f : 1.0f;

			// 加速した瞬間に引き切ってしまうと「引いている」感じが出ないので、遅れて伸び縮みさせる
			a_stat.currentPullBack +=
				(a_goalPullBack - a_stat.currentPullBack) * Camera::DampFactor(a_followParam.pullBackRate, a_dt);

			return a_followParam.offset.z + _distanceSign * a_stat.currentPullBack;
		}

		/// <summary>
		/// オービット回転を補間して返す
		/// </summary>
		Math::Quaternion UpdateOrbit(const Component::TPSFollowComponent& a_followParam, Component::TPSCameraStateComponent& a_stat, const Math::Quaternion& a_targetRot, float a_dt)
		{
			// これがそのままカメラの姿勢になる。元は視点角(クランプ済み)なので、
			// 自機の動きでは回らない = マウスの入力量と画面の回転が一致する。
			// 向きの補間を Lerp + 正規化にすると、ほぼ反対を向いた瞬間に破綻して
			// 高速に180度反転する。Slerp は最短経路で回るのでこの破綻が無い
			Math::Quaternion _curOrbit = a_stat.currentOrbit;
			if (_curOrbit.LengthSquared() < MIN_ORBIT_LENGTH_SQ) _curOrbit = a_targetRot;	// 未初期化保険

			Math::Quaternion _orbit = Math::Quaternion::Slerp(
				_curOrbit, a_targetRot, Camera::DampFactor(a_followParam.orbitRate, a_dt));
			_orbit.Normalize();
			a_stat.currentOrbit = _orbit;

			return _orbit;
		}

		/// <summary>
		/// 注視点(構図)を追従させて返す
		/// </summary>
		Math::Vector3 UpdateLookAtLocal(const Component::CameraFramingComponent* a_pFraming, const Component::TPSCameraStateComponent& a_stat, const Math::Vector3& a_goalLookAtLocal, float a_dt)
		{
			// 構図の設定を持たないカメラは目標の構図のまま
			if (!a_pFraming) return a_goalLookAtLocal;

			// カメラ空間のオフセットなので、そのまま補間してよい
			Math::Vector3 _lookAtLocal = Math::Vector3(a_stat.currentLookAtPos);
			_lookAtLocal += (a_goalLookAtLocal - _lookAtLocal)
				* Camera::DampFactor(a_pFraming->lookAtRate, a_dt);

			return _lookAtLocal;
		}

		/// <summary>
		/// ピボットを追従させて返す
		/// </summary>
		Math::Vector3 UpdatePivot(
			const Engine::ECS::SystemContext& a_ctx,
			const Component::CameraFramingComponent* a_pFraming,
			const Component::TPSFollowComponent& a_followParam,
			Component::TPSCameraStateComponent& a_stat,
			const Math::Vector3& a_goalPivot,
			const Math::Quaternion& a_orbit)
		{
			// デッドゾーンを持つカメラ : CameraDeadZoneSystem が決めたずれ(カメラ空間)を
			// 今のフレームの向きでワールドへ戻す。ずれがカメラと一緒に回るので、視点を回しても距離が変わらない
			if (a_pFraming)
			{
				const Math::Vector3 _framedPivot = a_goalPivot + Math::Vector3::Transform(a_stat.currentFramingOffset, a_orbit);
				a_stat.currentGoalPos = _framedPivot;
				return _framedPivot;
			}

			// デッドゾーンを持たないカメラは指数減衰で自機へ寄せる
			Math::Vector3 _pivot = a_stat.currentGoalPos;

			const float _tH = Camera::DampFactor(a_followParam.posRateHorizontal, a_ctx.dt);
			const float _tV = Camera::DampFactor(a_followParam.posRateVertical, a_ctx.dt);

			_pivot.x += (a_goalPivot.x - _pivot.x) * _tH;
			_pivot.z += (a_goalPivot.z - _pivot.z) * _tH;
			_pivot.y += (a_goalPivot.y - _pivot.y) * _tV;

			a_stat.currentGoalPos = _pivot;

			return _pivot;
		}
	}

	void TPSCameraFollowSystem::Init(Engine::ECS::World& a_world)
	{
		// 書くのはカメラ自身の姿勢(LocalTransform)と追従状態(TPSCameraState)だけ。
		// FollowTarget / TPSFollow(位置と追従の設定)は読むだけなので const
		a_world.ActiveEachTask<const Component::FollowTargetComponent, const Component::TPSFollowComponent, Component::LocalTransformComponent, Component::TPSCameraStateComponent>(
			Engine::ECS::ESystemPhase::Camera,
			"TPSCameraFollowSystem",
			[](
				Engine::ECS::Entity a_self,
				const Engine::ECS::SystemContext& a_ctx,
				const Component::FollowTargetComponent& a_followComp,
				const Component::TPSFollowComponent& a_followParam,
				Component::LocalTransformComponent& a_trs,
				Component::TPSCameraStateComponent& a_stat
			)
			{
				// ターゲットの情報を集める
				TargetData _targetData = {};
				if (!GetTargetData(a_ctx, a_followComp.target, _targetData)) return;

				const auto* _pSpeedResponse	= FindOwnComponent<Component::CameraSpeedResponseComponent>(a_ctx, a_self);
				const auto* _pFovResponse	= FindOwnComponent<Component::CameraFovResponseComponent>(a_ctx, a_self);
				const auto* _pFraming		= FindOwnComponent<Component::CameraFramingComponent>(a_ctx, a_self);

				// 追従目標を計算
				const CameraGoal _goal = CalcCameraGoal(_targetData, a_followParam, _pSpeedResponse, a_stat, a_ctx.dt);
				SnapOnFirstFrame(_pFovResponse, _goal, a_stat);

				// カメラ状態を更新
				const float _distanceToCamera	= UpdatePullBack(a_followParam, a_stat, _goal.pullBack, a_ctx.dt);
				const Math::Quaternion _orbit	= UpdateOrbit(a_followParam, a_stat, _goal.orbit, a_ctx.dt);
				const Math::Vector3 _lookAtLocal = UpdateLookAtLocal(_pFraming, a_stat, _goal.lookPosLocal, a_ctx.dt);
				const Math::Vector3 _pivot		= UpdatePivot(a_ctx, _pFraming, a_followParam, a_stat, _goal.pos, _orbit);

				// カメラ空間の3軸(この回転で作った基底)
				const Math::Vector3 _camRight   = Math::Vector3::Transform(Math::Vector3::Right(), _orbit);
				const Math::Vector3 _camUp      = Math::Vector3::Transform(Math::Vector3::Up(), _orbit);
				const Math::Vector3 _camForward = Math::Vector3::Transform(Math::Vector3::Forward(), _orbit);

				// カメラ位置 : ピボットの後方へ距離d、そこから構図オフセットぶんカメラ空間でずらす。
				// 注視点を「カメラをずらす量」として使うので、どれだけ上下を向いても姿勢は視点角のまま = 横にそれない

				// カメラをピボット位置からカメラの前方向に現在保とうとしている距離分離れる
				a_trs.pos = _pivot + _camForward * _distanceToCamera;

				// 注視点分ずらして追従対象をカメラ内に収める
				a_trs.pos += _camRight * _lookAtLocal.x;		// 横方向に注視点分ずらす
				a_trs.pos += _camUp * _lookAtLocal.y;			// 縦方向に注視点分ずらす
				a_trs.pos += _camForward * _lookAtLocal.z;		// 後ろ方向に注視点分ずらす

				// カメラの姿勢はオービット回転そのもの。LookAt を通さないので、真上/真下でも破綻しない
				a_trs.quat = _orbit;
				a_trs.isDirty = true;

				a_stat.currentLookAtPos = _lookAtLocal;	// 保持するのはカメラ空間の相対座標

				// 解決後の注視点(他システム参照用)。カメラが実際に向いている先
				a_stat.lookAtPosWorld = _pivot + Math::Vector3::Transform(_lookAtLocal, _orbit);

			}
		)
		// 絞り込みに使わない読み : 追従先の位置・視点角・構図・速さ、自分の速度レスポンス・画角・構図の設定
		.Reads<Component::LocalTransformComponent, Component::LookAngleComponent, Component::CameraFocusTargetComponent, Component::ActualVelocityComponent, Component::DesiredVelocityComponent, Component::CameraFramingComponent, Component::CameraSpeedResponseComponent, Component::CameraFovResponseComponent>();
	}
}
