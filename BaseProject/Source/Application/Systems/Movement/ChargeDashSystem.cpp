#include "ChargeDashSystem.h"

#include "Engine/ECS/World/World.h"

#include "Application/Components/Movement/DesiredVelocityComponent.h"
#include "Application/Components/Movement/ActualVelocityComponent.h"
#include "Application/Components/Movement/MoveIntentComponent.h"
#include "Application/Components/Movement/LookAngleComponent.h"
#include "Application/Components/Movement/ChargeDashComponent.h"
#include "Application/Components/Movement/BoostStateComponent.h"

namespace App::System
{
	//==============================================================================
	// ChargeDashSystem
	//
	// ジャンプを溜めて撃ち出すチャージダッシュの進行。
	// 溜め → 発動 → 直進 → 停止 の一本道を、ChargeDashComponent の上で回す。
	//
	// ・進む軸は発動した瞬間に1回だけ決めて dashDir へ焼き付ける。
	//   ブースト(RobotBoostSystem)は毎フレーム入力から向きを作り直すので曲がれるが、
	//   こちらは焼き付けた軸しか使わないので曲がれない。視点を回しても軌道は変わらない。
	//
	//   ただし軸から外れた向きへは動かせる。入力から進行軸の成分を抜いた残りを
	//   dashStrafeSpeed で足すことで、突っ込みながら横へ流せる。
	//   軸に沿った成分は落としているので、前を押しても速くならず、
	//   後ろを押したときは加速ではなく停止(brakeDot)の側で拾われる。
	//   上下は入力ぶんをそのまま dashVerticalSpeed で足す。
	//
	// ・止まるのは「エネルギーが尽きたとき」と「逆入力が入ったとき」の2つだけで、
	//   時間では止まらない。エネルギーはブーストと同じ燃料(BoostStateComponent)を吸う。
	//   燃料は RobotBoostSystem が毎フレーム回復させているので、
	//   dashFuelPerSec がその回復量を上回っていないと永久に飛べてしまう。
	//
	//   BoostStateComponent はクエリに入れずに RefData で引く。
	//   ブーストを持たない機体もダッシュの対象から外さないため(持たない相手は燃料が尽きない)。
	//   燃料を書く順序は RobotBoostSystem → こちら(読み書きの依存で決まる)。
	//
	// ・速度の入れ方
	//   DesiredVelocityComponent(目標速度)だけを書くと、実速度は MovementIntegrationSystem が
	//   MovementParamsComponent.acceleration で追いかける。プレイヤーの加速度は 150 前後なので
	//   dashSpeed 90 に乗るまで 0.6 秒ほどかかり、ダッシュが終わる頃にようやく最高速になる。
	//   撃ち出しの手応えが出ないので、実速度(ActualVelocityComponent)にも同じ値を直接入れて
	//   その場で最高速へ乗せる。目標と実速度が一致していれば、
	//   後段の MovementIntegrationSystem は差分 0 でそのまま通す。
	//
	//   実速度もクエリに入れずに RefData で引く。加減速を持たない機体(実速度を持たない)も
	//   対象から外さないため。持っているときだけ書く。
	//
	// ・実行帯は Physics。速度を書く仲間(GravitySystem / RobotBoostSystem)より後に
	//   登録して、ダッシュ中はこちらの値が最後に残るようにしている
	//   (書き手同士の順序は登録順で決まる。読み手の MovementIntegrationSystem とは
	//    Velocity の読み書きで辺が張られるので、登録位置に関わらず後ろへ回る)。
	//==============================================================================
	namespace
	{
		/// <summary>
		/// 目標速度と実速度へ同じ水平速度を入れる
		/// </summary>
		void ApplyHorizontalVelocity(Component::DesiredVelocityComponent& a_vel, Component::ActualVelocityComponent* a_pActual, const Math::Vector3& a_velocity)
		{
			a_vel.value.x = a_velocity.x;
			a_vel.value.z = a_velocity.z;

			if (a_pActual)
			{
				a_pActual->value.x = a_vel.value.x;
				a_pActual->value.z = a_vel.value.z;
			}
		}

		/// <summary>
		/// 溜めを最初から積み直す
		/// </summary>
		void ResetCharge(Component::ChargeDashComponent& a_dash)
		{
			a_dash.chargeTimer = 0.0f;
			a_dash.charge01    = 0.0f;
			a_dash.isCharging  = false;
			a_dash.isCharged   = false;
		}

		/// <summary>
		/// ダッシュのエネルギーを吸う。尽きたら true を返す
		/// </summary>
		bool ConsumeDashEnergy(const Component::ChargeDashComponent& a_dash, Component::BoostStateComponent* a_pBoost, float a_dt)
		{
			//------------------------------------------------------
			// エネルギーを吸う
			//
			// 直前に RobotBoostSystem が回復ぶんを足しているので、
			// 実際に減るのは dashFuelPerSec との差ぶん。
			// 回復量を下回る設定にすると尽きなくなる(その旨はエディターに出してある)
			//------------------------------------------------------
			bool _isEnergyEmpty = false;
			if (a_pBoost && a_dash.dashFuelPerSec > 0.0f)
			{
				a_pBoost->currentFuel -= a_dash.dashFuelPerSec * a_dt;
				if (a_pBoost->currentFuel <= 0.0f)
				{
					a_pBoost->currentFuel = 0.0f;
					_isEnergyEmpty = true;
				}
			}

			return _isEnergyEmpty;
		}

		/// <summary>
		/// ダッシュ中の速度(進行軸 + 横 + 上下)を書く
		/// </summary>
		void ApplyDashVelocity(
			const Component::ChargeDashComponent& a_dash,
			Component::DesiredVelocityComponent& a_vel,
			Component::ActualVelocityComponent* a_pActual,
			const Component::MoveIntentComponent& a_moveIntent,
			const Math::Vector3& a_inputDir,
			bool a_hasInput)
		{
			//--------------------------------------------------
			// 横へずらす
			//
			// 入力から進行軸の成分を抜いた残りだけを足す。
			// 抜いておかないと前入力で加速してしまい、
			// 「軸は変えられない」という決まりが崩れる。
			// 残りは軸と直交しているので、真横だけでなく
			// 斜め入力でも『はみ出したぶん』が素直に効く
			//--------------------------------------------------
			Math::Vector3 _velocity = a_dash.dashDir * a_dash.dashSpeed;

			if (a_hasInput && a_dash.dashStrafeSpeed > 0.0f)
			{
				const Math::Vector3 _side =
					a_inputDir - a_dash.dashDir * a_inputDir.Dot(a_dash.dashDir);

				_velocity += _side * a_dash.dashStrafeSpeed;
			}

			ApplyHorizontalVelocity(a_vel, a_pActual, _velocity);

			//--------------------------------------------------
			// 上下
			//
			// 上昇は溜めと同じ Space。出ている間は溜められないので取り合わない。
			// 下降は MoveIntent.y(急降下)がそのまま入っている
			//--------------------------------------------------
			const float _ascend =
				(a_dash.isUseJumpAscend && a_dash.isChargeIntent) ? 1.0f : 0.0f;

			const float _upInput =
				std::clamp(a_moveIntent.value.y + _ascend, -1.0f, 1.0f);

			if (a_dash.isKeepHeight)
			{
				// 直前に GravitySystem が足した落下ぶんを捨てて、入力ぶんだけにする
				a_vel.value.y = _upInput * a_dash.dashVerticalSpeed;
			}
			else
			{
				// 落ちながら進む。入力は重力に足す
				a_vel.value.y += _upInput * a_dash.dashVerticalSpeed;
			}
		}

		/// <summary>
		/// ダッシュ中の1フレーム。逆入力かエネルギー切れで止める
		/// </summary>
		void UpdateDashing(
			Component::ChargeDashComponent& a_dash,
			Component::DesiredVelocityComponent& a_vel,
			Component::ActualVelocityComponent* a_pActual,
			Component::BoostStateComponent* a_pBoost,
			const Component::MoveIntentComponent& a_moveIntent,
			const Math::Vector3& a_inputDir,
			bool a_hasInput,
			float a_dt)
		{
			a_dash.dashElapsed += a_dt;

			const bool _isEnergyEmpty = ConsumeDashEnergy(a_dash, a_pBoost, a_dt);

			// 進行方向の逆へ入力されたか(既定の操作なら S)。
			// キーではなくワールドでの向きで見ているので、
			// 視点を回して「進んでいる向きの逆」を入れても止まる。
			// 横入力は内積がほぼ 0 になるので、ここには引っ掛からない
			const bool _isBrake =
				a_hasInput && (a_inputDir.Dot(a_dash.dashDir) <= a_dash.brakeDot);

			if (_isBrake || _isEnergyEmpty)
			{
				// 抜けるときは 0 にせず少しだけ速度を残す。
				// いきなり止めると、そのフレームだけ画も操作も固まって見える
				const float _exitSpeed =
					a_dash.dashSpeed * std::clamp(a_dash.exitSpeedScale, 0.0f, 1.0f);

				ApplyHorizontalVelocity(a_vel, a_pActual, a_dash.dashDir * _exitSpeed);

				a_dash.isDashing = false;
				a_dash.dashElapsed = 0.0f;
				a_dash.coolTimer = a_dash.coolTime;
			}
			else
			{
				ApplyDashVelocity(a_dash, a_vel, a_pActual, a_moveIntent, a_inputDir, a_hasInput);
			}

			// 出ている間は溜め直せない(押しっぱなしで出た直後に溜まり始めないように)
			ResetCharge(a_dash);
		}

		/// <summary>
		/// 溜めを進め、溜まり具合を書く
		/// </summary>
		void UpdateCharge(Component::ChargeDashComponent& a_dash, float a_dt)
		{
			//----------------------------------------------------------
			// 溜め
			//
			// クールタイム中は溜め始められない。押しっぱなしのまま待たれると
			// 明けた瞬間に溜まってしまうので、明けてから積み始める
			//----------------------------------------------------------
			const bool _canCharge = (a_dash.coolTimer <= 0.0f);

			if (a_dash.isChargeIntent && _canCharge)
			{
				a_dash.chargeTimer += a_dt;
				if (a_dash.chargeTime > 0.0f)
				{
					// 溜まりきってからも押し続けられるので、上限で止めておく
					a_dash.chargeTimer = (std::min)(a_dash.chargeTimer, a_dash.chargeTime);
				}
				a_dash.isCharging = true;
			}
			else
			{
				a_dash.isCharging = false;
			}

			// 溜まり具合。chargeTime が 0 なら押した瞬間から溜まりきっている扱い
			a_dash.charge01 = (a_dash.chargeTime > 0.0f)
				? std::clamp(a_dash.chargeTimer / a_dash.chargeTime, 0.0f, 1.0f)
				: ((a_dash.isCharging || a_dash.isChargeRelease) ? 1.0f : 0.0f);

			// 溜まりきったかは積んだ時間だけで見る。
			// 離したフレームは isCharging が倒れているので、
			// 「押しているか」を混ぜると離した瞬間に発動できなくなる
			a_dash.isCharged = (a_dash.charge01 >= 1.0f);
		}

		/// <summary>
		/// 発動 : 向きを1回だけ決めて焼き付け、最高速で撃ち出す
		/// </summary>
		void FireDash(
			Component::ChargeDashComponent& a_dash,
			Component::DesiredVelocityComponent& a_vel,
			Component::ActualVelocityComponent* a_pActual,
			const Math::Vector3& a_forward,
			const Math::Vector3& a_inputDir,
			bool a_hasInput)
		{
			//----------------------------------------------------------
			// 発動
			//
			// 向きはここで1回だけ決めて焼き付ける。以降は入力を見ない
			//----------------------------------------------------------
			Math::Vector3 _dir = (a_dash.isUseMoveDir && a_hasInput) ? a_inputDir : a_forward;
			_dir.y = 0.0f;

			const float _lenSq = _dir.LengthSquared();
			if (_lenSq > 1e-6f)
			{
				_dir /= std::sqrt(_lenSq);
			}
			else
			{
				// 視点がほぼ真上/真下でも水平の向きは作れるが、念のための保険
				_dir = { 0.0f, 0.0f, 1.0f };
			}

			a_dash.dashDir      = _dir;
			a_dash.isDashing    = true;
			a_dash.isJustDashed = true;
			a_dash.dashElapsed  = 0.0f;

			ResetCharge(a_dash);

			// 出たフレームからいきなり最高速で進む。
			// 横と上下は次のフレームから(出た瞬間はまっすぐ撃ち出したい)
			ApplyHorizontalVelocity(a_vel, a_pActual, _dir * a_dash.dashSpeed);
			if (a_dash.isKeepHeight)
			{
				a_vel.value.y = 0.0f;
			}
		}
	}

	void ChargeDashSystem::Init(Engine::ECS::World& a_world)
	{
		a_world.ActiveEachTask<Component::ChargeDashComponent, Component::DesiredVelocityComponent, const Component::MoveIntentComponent,
			const Component::LookAngleComponent>(
			Engine::ECS::ESystemPhase::Physics,
			"ChargeDashSystem",
			[](
				Engine::ECS::Entity a_self,
				const Engine::ECS::SystemContext& a_ctx,
				Component::ChargeDashComponent& a_dash,
				Component::DesiredVelocityComponent& a_vel,
				const Component::MoveIntentComponent& a_moveIntent,
				const Component::LookAngleComponent& a_look
			)
			{
				// 出た瞬間の印は1フレームだけ立てたいので、毎フレーム倒しておく
				a_dash.isJustDashed = false;

				// 入力の向きを水平のワールド方向へ直す。発動時の進行方向と、逆入力で止める判定の両方で使う。
				// 水平前方 = (sinYaw, 0, cosYaw) / 右 = (cosYaw, 0, -sinYaw) は
				// RobotBoostSystem・CharacterMovementSystem と同じ組み立て
				const float _yawRad = DirectX::XMConvertToRadians(a_look.Yaw);
				const float _sinY = std::sin(_yawRad);
				const float _cosY = std::cos(_yawRad);

				const Math::Vector3 _forward(_sinY, 0.0f, _cosY);

				Math::Vector3 _inputDir =
					_forward * a_moveIntent.value.z +
					Math::Vector3(_cosY, 0.0f, -_sinY) * a_moveIntent.value.x;

				const bool _hasInput = (_inputDir.LengthSquared() > 1e-6f);
				if (_hasInput)
				{
					_inputDir.Normalize();
				}

				// 実速度は加速度を飛ばして最高速へ乗せるために直接書く(持っているときだけ)
				Component::ActualVelocityComponent* _pActual = a_ctx.pWorld->RefData<Component::ActualVelocityComponent>(a_self);

				// ダッシュを支えるエネルギー。ブーストと同じ燃料を吸う
				// (持っていない相手は尽きないので、逆入力でしか止まらない)
				Component::BoostStateComponent* _pBoost = a_ctx.pWorld->RefData<Component::BoostStateComponent>(a_self);

				// クールタイムを進める
				if (a_dash.coolTimer > 0.0f)
				{
					a_dash.coolTimer = (std::max)(0.0f, a_dash.coolTimer - a_ctx.dt);
				}

				if (a_dash.isDashing)
				{
					UpdateDashing(a_dash, a_vel, _pActual, _pBoost, a_moveIntent, _inputDir, _hasInput, a_ctx.dt);
					return;
				}

				UpdateCharge(a_dash, a_ctx.dt);

				// 既定は「溜まりきってから離した瞬間」。isAutoRelease なら溜まりきったフレームでそのまま出る
				const bool _isFire = a_dash.isCharged && (a_dash.isAutoRelease || a_dash.isChargeRelease);
				if (_isFire)
				{
					FireDash(a_dash, a_vel, _pActual, _forward, _inputDir, _hasInput);
				}
				else if (!a_dash.isChargeIntent)
				{
					// 溜まりきる前に離したら積み直し。
					// 押していない間もここを通るので、溜めは押し続けたぶんだけになる
					ResetCharge(a_dash);
				}
			}
		)
		// 絞り込みに使わない読み書き : 実速度とブーストの燃料を RefData で触る(持っている機体だけ)。
		// 燃料を読むので、回復させる RobotBoostSystem の後ろに並ぶ
		.Reads<Component::BoostStateComponent>()
		.Writes<Component::ActualVelocityComponent, Component::BoostStateComponent>();
	}
}
