#include "RobotBoostSystem.h"

#include "Engine/ECS/World/World.h"

#include "Application/Components/Movement/DesiredVelocityComponent.h"
#include "Application/Components/Movement/BoostParamsComponent.h"
#include "Application/Components/Movement/MoveIntentComponent.h"
#include "Application/Components/Movement/LookAngleComponent.h"
#include "Application/Components/Movement/ActualVelocityComponent.h"

namespace App::System
{
	//==============================================================================
	// RobotBoostSystem
	//
	// ブーストの推力を「進みたい向き」へ与える。
	//
	// ・向きは視点(LookAngle)の Yaw を基準に組み立てる。
	//   移動入力(前後左右)は水平のまま。視点をどれだけ上下させても
	//   地表を滑る挙動になり、歩いている方向とブーストで飛ぶ方向も一致する。
	//   上下の移動入力(MoveIntent.y ＝ 急降下、人型ボスの高度合わせ)があるときだけ、
	//   ワールドの上下をその分だけ足す。前後左右と混ぜれば斜め上下に飛ぶ。
	//
	// ・入力がまったく無いときは何もしない(燃料も使わない)。
	//   以前は入力なしのブーストが真上への上昇だったが、上昇は専用のボタン
	//   (BoostIntentComponent::isAscendIntent)に分けた。
	//
	// ・上昇(isAscendIntent)
	//   押している間、ASCEND_SPEED で真上へ上がり、boostFuelPerSec ずつ燃料を使う。
	//   ダッシュ(boostPower)ほど速くはしない。燃料が尽きたら上がらない。
	//   上昇中もブーストは使える。
	//     移動入力あり : その方向へ水平にダッシュし、上昇はそのまま続く
	//     移動入力なし : 上昇の向き(真上)へ boostPower でダッシュする
	//   上昇だけでも「向き」があるので、Shift を押せば何かしら飛べる。
	//
	//   水平前方 = (sinYaw, 0, cosYaw)
	//   右       = (cosYaw, 0, -sinYaw)
	//   左手系 +Z 前方で、TPSCameraFollowSystem がカメラ姿勢に使っている
	//   CreateFromYawPitchRoll(Yaw, -Pitch, 0) と同じ向き(Pitch が正で上向き)。
	//   水平成分だけ見れば CharacterMovementSystem の式と一致する。
	//
	// ・速度そのものを差し替える(以前のように今の速度に倍率を掛けない)。
	//   倍率方式だと止まっている時は 0 に何を掛けても 0 で飛べず、
	//   ステートの都合で速度が潰されている時(canMove が false 等)も効かなかった。
	//   boostPower は「ブースト時の速度(m/秒)」として扱う。
	//
	// ・Y を書くのは上下の移動入力があるときと上昇中だけ。そのときは直前に GravitySystem が足した
	//   落下ぶんも打ち消されるので、吹かしている間は上下の入力で高度を操れる。
	//   水平ブースト中は Y に触らないので、いつも通り落下する。
	//
	// ・DesiredVelocityComponent は目標速度で、実際の移動は MovementIntegrationSystem が
	//   MovementParamsComponent の加速度/減速度で追従させる。ここで差し替えても急にワープはしない。
	//   (水平だけが加減速の対象。上下は目標速度がそのまま出る)
	//
	// ・踏み込み(タップブースト)
	//   押した瞬間だけ倍率を掛けても効かない。目標速度は実速度が加速度で追いかける作りで、
	//   プレイヤーの加速度は 150 前後。1フレーム(1/60秒)では 2.5m/秒 ほどしか乗らないうちに
	//   目標が元へ戻ってしまうので、倍率がまるごと均されて消えていた。
	//
	//   直すにあたって2つ入れてある。
	//     (1) 蹴り出した瞬間は実速度(ActualVelocityComponent)へ直接書いて、
	//         その場で最高速へ乗せる(ChargeDashSystem と同じ手)
	//     (2) tapBoostTime のあいだ目標速度を倍率から boostPower まで落としていく。
	//         実速度はそれを追いかけるので、一番速い瞬間から徐々に遅くなる
	//
	//   踏み込みの向きは蹴り出したときのものを使う。毎フレーム入力から取り直すと、
	//   途中でスティックを離した瞬間に勢いが消えてしまう。
	//==============================================================================
	namespace
	{
		// 上昇ボタンでの上昇の速さ(m/秒)。ダッシュ(boostPower)より遅く、落下より十分速く。
		// BoostParamsComponent の保存値にしないのは、足すと既存のバイナリ(.ob*)を
		// すべて保存し直す必要があるため。機体ごとに変えたくなったら保存値へ移す
		constexpr float ASCEND_SPEED = 20.0f;

		/// <summary>
		/// 押していない間だけ燃料を回復する
		/// </summary>
		void RegenerateFuel(const Component::BoostIntentComponent& a_intent, const Component::BoostParamsComponent& a_boost, Component::BoostStateComponent& a_state, float a_dt)
		{
			//----------------------------------------------------------
			// 燃料の回復
			//
			// 押している間は回復しない。
			// 回復と消費が同じフレームで走ると、実際に減るのは差ぶんだけになり、
			// 「回復量を上回る消費を設定しないと永久に飛べる」状態になっていた。
			// 押してから離すまでは回復を止めて、消費した量がそのまま減るようにする。
			//
			// 上限で頭打ちにするのも兼ねる。以前は超えてから止めていたので、
			// 満タンのフレームに1回ぶん余分に足されて max をわずかに超えていた
			//
			// 上昇も燃料を使うので、押している間は同じく回復を止める
			//----------------------------------------------------------
			if (!a_intent.isBoostIntent && !a_intent.isAscendIntent)
			{
				a_state.currentFuel = (std::min)(
					a_state.currentFuel + a_boost.fuelRegeneration * a_dt,
					a_boost.maxFuel);
			}
		}

		/// <summary>
		/// 進む向きを決める。上下を書くべきフレームなら a_outApplyVertical を立てる。
		/// 入力がまったく無ければ 0 ベクトルを返す
		/// </summary>
		/// <param name="a_look">視点(Yaw を水平の基準にする)</param>
		/// <param name="a_moveIntent">移動入力(Y は急降下・人型ボスの高度合わせ)</param>
		/// <param name="a_isAscend">上昇ボタンを押しているか。ほかに入力が無ければ真上を向く</param>
		/// <param name="a_outApplyVertical">上下の速度を書くべきなら true</param>
		Math::Vector3 CalcBoostDir(
			const Component::LookAngleComponent& a_look,
			const Component::MoveIntentComponent& a_moveIntent,
			bool a_isAscend,
			bool& a_outApplyVertical)
		{
			//----------------------------------------------------------
			// 進む向きを決める
			//----------------------------------------------------------
			// 上下は入力だけで決めるので Pitch は使わない
			const float _yawRad = DirectX::XMConvertToRadians(a_look.Yaw);

			const float _sinY = std::sin(_yawRad);
			const float _cosY = std::cos(_yawRad);

			// 移動入力(前後左右)は水平のまま合成する。
			// 前後の軸から Pitch を抜いてあるので、視点を上下しても水平に滑る
			Math::Vector3 _dir =
				Math::Vector3(_sinY, 0.0f, _cosY) * a_moveIntent.value.z +
				Math::Vector3(_cosY, 0.0f, -_sinY) * a_moveIntent.value.x;

			// 上下を付けるのは「上下の移動入力があるとき」だけ
			a_outApplyVertical = false;

			// 上下入力(MoveIntent.y ＝ 急降下で下、人型ボスは高度合わせ)ぶんを足す
			if (std::fabs(a_moveIntent.value.y) > 1e-6f)
			{
				_dir.y += a_moveIntent.value.y;
				a_outApplyVertical = true;
			}

			// 上昇ボタンだけを押しているなら、上昇の向き(真上)へダッシュする。
			// 移動入力もあるときは水平のダッシュにして、上昇は ApplyAscend に任せる
			// (混ぜて正規化すると、水平のダッシュが遅くなるため)
			if (a_isAscend && _dir.LengthSquared() <= 1e-6f)
			{
				_dir = { 0.0f, 1.0f, 0.0f };
				a_outApplyVertical = true;
			}

			// 入力がまったく無いときは向きなし(0)を返す。呼ぶ側は吹かさない。
			//
			// 向きが決まらないときは、踏み込みが残っていればそちらだけで押し出す
			const float _lenSq = _dir.LengthSquared();
			if (_lenSq > 1e-6f) _dir /= std::sqrt(_lenSq);
			else                _dir = { 0.0f, 0.0f, 0.0f };

			return _dir;
		}

		/// <summary>
		/// 水平に押し出し、継続ぶんの燃料を払う。踏み込みで押したなら true を返す
		/// </summary>
		bool ApplyHorizontalPush(
			const Component::BoostParamsComponent& a_boost,
			Component::BoostStateComponent& a_state,
			Component::DesiredVelocityComponent& a_vel,
			const Math::Vector3& a_dir,
			bool a_isTap,
			bool a_isHold,
			bool a_isBoostInput,
			float a_dt)
		{
			//----------------------------------------------------------
			// 水平の押し出し
			//
			// 踏み込みが残っている間は、蹴り出した向きへ
			// tapBoostScale 倍から boostPower まで落としながら押す。
			// 一番速いのは蹴り出した瞬間で、そこから徐々に遅くなる。
			//
			// 踏み込みが切れていれば、押している間だけ boostPower で押す
			//----------------------------------------------------------
			const bool _isTapPush =
				(a_state.tapBoostTimer > 0.0f) &&
				(a_boost.tapBoostTime > 0.0f) &&
				(a_state.tapBoostDir.LengthSquared() > 1e-6f);

			if (_isTapPush)
			{
				// 1(蹴り出した瞬間) → 0(踏み込み終わり)
				const float _tapRate =
					std::clamp(a_state.tapBoostTimer / a_boost.tapBoostTime, 0.0f, 1.0f);

				const float _speed = a_boost.boostPower *
					(1.0f + (a_boost.tapBoostScale - 1.0f) * _tapRate);

				a_vel.value.x = a_state.tapBoostDir.x * _speed;
				a_vel.value.z = a_state.tapBoostDir.z * _speed;
			}
			else if (a_isBoostInput && (a_dir.x != 0.0f || a_dir.z != 0.0f))
			{
				a_vel.value.x = a_dir.x * a_boost.boostPower;
				a_vel.value.z = a_dir.z * a_boost.boostPower;
			}

			// 押しっぱなしの継続ぶん。踏み込み中は蹴り出しで払い済みなので取らない
			if (a_isHold && !a_isTap && !_isTapPush)
			{
				a_state.currentFuel -= a_boost.boostFuelPerSec * a_dt;
			}

			return _isTapPush;
		}

		/// <summary>
		/// 蹴り出した瞬間だけ実速度へも直接入れる
		/// </summary>
		void ApplyTapToActual(const Engine::ECS::SystemContext& a_ctx, Engine::ECS::Entity a_self, const Component::DesiredVelocityComponent& a_vel)
		{
			//----------------------------------------------------------
			// 蹴り出した瞬間だけ実速度へも直接入れる
			//
			// 目標速度だけだと、実速度が乗るまでに加速度ぶんの時間がかかる。
			// 踏み込みは「押した瞬間が一番速い」ことに意味があるので、
			// 加速を飛ばしてその場で最高速へ乗せる(ChargeDashSystem と同じ手)。
			//
			// 実速度(ActualVelocityComponent)はクエリに入れずに RefData で引く。
			// 加減速を持たない機体(実速度を持たない)も対象から外さないため。
			// RefData は持っていないコンポーネントなら nullptr を返す
			//----------------------------------------------------------
			if (auto* _pActual = a_ctx.pWorld->RefData<Component::ActualVelocityComponent>(a_self))
			{
				_pActual->value.x = a_vel.value.x;
				_pActual->value.z = a_vel.value.z;
			}
		}

		/// <summary>
		/// 上下は該当する場合だけ書く
		/// </summary>
		void ApplyVerticalBoost(const Math::Vector3& a_dir, float a_boostPower, Component::DesiredVelocityComponent& a_vel)
		{
			// 上下は該当する場合だけ。触らない間は Y が残るので、
			// 直前に GravitySystem が足した落下ぶんがそのまま効く
			//
			// ※ 初動の tapBoostScale は上下には掛けない。
			//   水平は MovementIntegrationSystem の加減速が初動を均してくれるので
			//   倍率が「踏み込み」として効くが、上下は目標速度がそのまま実速度に
			//   なるため、倍率ぶんがそのフレームの移動量に直接乗る。
			//   boostPower 30 / tapBoostScale 2 / 60fps だと1フレームで 1m 上へ跳び、
			//   上入力だけでブーストしたときに瞬間移動して見えていた。
			// ※ 押しているフレームだけ。踏み込みの余韻で離しているだけのときに
			//   上下を書くと、蹴り出した後に手を離しても浮き続ける
			a_vel.value.y = a_dir.y * a_boostPower;
		}

		/// <summary>
		/// 上昇ボタンを押している間、燃料を使って真上へ上げる
		/// </summary>
		/// <param name="a_intent">上昇の入力</param>
		/// <param name="a_boost">毎秒の燃料(boostFuelPerSec)</param>
		/// <param name="a_state">燃料を減らす</param>
		/// <param name="a_vel">上下の目標速度を書く</param>
		/// <param name="a_dt">経過秒数</param>
		/// <returns>このフレームで上昇したなら true</returns>
		bool ApplyAscend(
			const Component::BoostIntentComponent& a_intent,
			const Component::BoostParamsComponent& a_boost,
			Component::BoostStateComponent& a_state,
			Component::DesiredVelocityComponent& a_vel,
			float a_dt)
		{
			if (!a_intent.isAscendIntent) return false;

			// 燃料が尽きたら上がらない(重力でそのまま落ちる)
			if (a_state.currentFuel <= 0.0f) return false;

			a_state.currentFuel = (std::max)(0.0f, a_state.currentFuel - a_boost.boostFuelPerSec * a_dt);

			// 直前に GravitySystem が足した落下ぶんも、ここで差し替えて打ち消す。
			// 同じフレームで上へのダッシュをするときは、後で ApplyVerticalBoost が上書きする
			a_vel.value.y = ASCEND_SPEED;
			return true;
		}
	}

	void RobotBoostSystem::Init(Engine::ECS::World& a_world)
	{
		a_world.ActiveTask<const Component::BoostParamsComponent, const Component::BoostIntentComponent, Component::BoostStateComponent,
			Component::DesiredVelocityComponent, const Component::MoveIntentComponent, const Component::LookAngleComponent>(
			Engine::ECS::ESystemPhase::Physics,
			"RobotBoostSystem",
			[]
			(
				Engine::ECS::Chunk* a_pChunk,
				uint32_t a_count,
				const Engine::ECS::SystemContext& a_ctx,
				std::span<const Component::BoostParamsComponent> a_boostArray,
				std::span<const Component::BoostIntentComponent> a_intentArray,
				std::span<Component::BoostStateComponent> a_stateArray,
				std::span<Component::DesiredVelocityComponent> a_velArray,
				std::span<const Component::MoveIntentComponent> a_moveIntentArray,
				std::span<const Component::LookAngleComponent> a_lookArray
			)
			{
				for (size_t _i = 0; _i < a_count; ++_i)
				{
					const Component::BoostParamsComponent&  _boostComp  = a_boostArray[_i];
					const Component::BoostIntentComponent&  _intent     = a_intentArray[_i];
					Component::BoostStateComponent&         _state      = a_stateArray[_i];
					Component::DesiredVelocityComponent&           _velComp    = a_velArray[_i];
					const Component::MoveIntentComponent&   _moveIntent = a_moveIntentArray[_i];
					const Component::LookAngleComponent&    _lookComp   = a_lookArray[_i];

					// 実際に飛べたかどうかは毎フレームここで決め直す
					_state.isBoosting = false;

					RegenerateFuel(_intent, _boostComp, _state, a_ctx.dt);

					// 踏み込みの残り時間を進める
					if (_state.tapBoostTimer > 0.0f)
					{
						_state.tapBoostTimer = (std::max)(0.0f, _state.tapBoostTimer - a_ctx.dt);
					}

					// 上昇はブーストのボタンとは別に効く。下の continue より前に済ませる
					const bool _isAscending = ApplyAscend(_intent, _boostComp, _state, _velComp, a_ctx.dt);
					_state.isBoosting = _isAscending;

					// 押した瞬間と押しっぱなしは同じフレームで両方成立するので、初動を優先する
					const bool _isTap  = _intent.isBoostTriger;
					const bool _isHold = _intent.isBoostIntent;

					// 今このフレームで吹かす入力が来ているか
					const bool _isBoostInput = (_isTap || _isHold);

					// 踏み込みが残っている間は、離していても水平の押し出しだけ続ける
					const bool _isTapActive = (_state.tapBoostTimer > 0.0f);

					if (!_isBoostInput && !_isTapActive) continue;

					// 使用量より燃料が下回っていたらブーストできない。
					// 踏み込みは蹴り出したときに払い済みなので、残っている間は止めない
					if (!_isTapActive && _state.currentFuel <= _boostComp.boostFuel) continue;

					bool _applyVertical = false;
					const Math::Vector3 _dir = CalcBoostDir(_lookComp, _moveIntent, _isAscending, _applyVertical);

					// 移動の入力が無いときは、ブーストを押しても何もしない(燃料も使わない)。
					// 踏み込みの残りだけは、蹴り出した向きへ押し出し続ける
					const bool _hasDir = (_dir.LengthSquared() > 1e-6f);
					if (!_hasDir && !_isTapActive) continue;

					// 実際に吹かすのは、入力が来ていて向きもあるときだけ
					const bool _isThrust = (_isBoostInput && _hasDir);

					//----------------------------------------------------------
					// 蹴り出し : 燃料を払って踏み込みを始める
					//
					// 向きも一緒に覚える。毎フレーム入力から取り直すと、
					// 途中で入力を切った瞬間に向きが飛んでしまう
					//----------------------------------------------------------
					const bool _isTapStart = (_isTap && _hasDir);
					if (_isTapStart)
					{
						_state.currentFuel -= _boostComp.boostFuel;
						_state.tapBoostTimer = (std::max)(_boostComp.tapBoostTime, 0.0f);
						_state.tapBoostDir = { _dir.x, 0.0f, _dir.z };
					}

					const bool _isTapPush = ApplyHorizontalPush(_boostComp, _state, _velComp, _dir, _isTapStart, (_isHold && _hasDir), _isThrust, a_ctx.dt);

					if (_isTapStart && _isTapPush && a_ctx.pWorld)
					{
						ApplyTapToActual(a_ctx, a_pChunk->entityData[_i], _velComp);
					}

					if (_applyVertical && _isThrust)
					{
						ApplyVerticalBoost(_dir, _boostComp.boostPower, _velComp);
					}

					// 噴射の演出と音はここを見ている(上昇もブーストの噴射として見せる)。
					// 踏み込みの余韻だけのフレームと、向きが無くて吹かしていないフレームは含めない
					_state.isBoosting = (_isAscending || _isThrust);
				}
			}
		)
		// 順序 : 重力が足した落下ぶんを、上下のブーストで打ち消せるよう後に置く
		.After("GravitySystem")
		// 絞り込みに使わない書き込み : 蹴り出しで実速度を RefData で書く(持っている機体だけ)
		.Writes<Component::ActualVelocityComponent>();
	}
}
