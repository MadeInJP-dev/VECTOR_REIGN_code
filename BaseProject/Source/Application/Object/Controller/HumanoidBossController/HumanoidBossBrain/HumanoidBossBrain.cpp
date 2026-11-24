#include "HumanoidBossBrain.h"

// エンジン
#include "Engine/Persistence/Archive/Archive.h"
#include "Engine/EditorField/EditorField.h"

namespace App::Object
{
	namespace
	{
		// 角度(度)を -180..180 へ畳む。視点角は加算し続けるので大きな値になり得る
		float WrapDeg180(float a_deg)
		{
			a_deg = std::fmod(a_deg + 180.0f, 360.0f);
			if (a_deg < 0.0f) a_deg += 360.0f;
			return a_deg - 180.0f;
		}

		// 現在角から目標角へ、1フレームぶんの上限つきで寄せる(度)
		float MoveTowardDeg(float a_current, float a_target, float a_maxDelta)
		{
			const float _diff = WrapDeg180(a_target - a_current);
			if (a_maxDelta <= 0.0f) return a_current + _diff;
			return a_current + std::clamp(_diff, -a_maxDelta, a_maxDelta);
		}

		// 間隔 ± 揺らぎ。同じ周期で動くと読まれてしまうので散らす
		float NextInterval(float a_base, float a_random)
		{
			return std::max(Math::Random::Deviation(a_base, a_random), 0.05f);
		}
	}

	void HumanoidBossBrain::Reset()
	{
		m_maneuver = EHumanoidBossManeuver::Wait;

		// 戦闘に入った最初のフレームでパターンを引き直させる
		m_patternTimer    = 0.0f;
		m_strafeHoldTimer = 0.0f;
	}

	//======================================================================================
	// 1フレームぶん考える
	//======================================================================================
	//======================================================================================
	// 1フレームぶん考える
	//======================================================================================
	HumanoidBossOrder HumanoidBossBrain::Think(const HumanoidBossSense& a_sense, bool a_isCombat, float a_dt)
	{
		HumanoidBossOrder _order = {};
		_order.lookYaw   = a_sense.lookYaw;
		_order.lookPitch = a_sense.lookPitch;

		//==========================================================
		// 戦闘前 / 相手なし : その場で待つ
		//----------------------------------------------------------
		// 入力を全部 0 にするだけでよい。移動も発射もこの入力を見ている
		// システムが担当しているので、ここで止めれば何も起きない。
		// 重力は生きているので、浮いていれば降りて着地する。
		//==========================================================
		if (!a_isCombat || !a_sense.hasTarget)
		{
			Reset();
			m_distance = a_sense.hasTarget ? a_sense.targetDistance : 0.0f;
			return _order;
		}

		const HumanoidBossParams& _p = m_params;

		UpdatePattern(a_dt);
		const PatternProfile _profile = MakeProfile(m_pattern);

		// 狙点と視点角
		float _distance = 0.0f;
		float _desiredYaw = 0.0f;
		DecideAim(a_sense, a_dt, _order, _distance, _desiredYaw);

		// 移動 : 前後・横・上下(視点基準の移動入力。プレイヤーのスティック入力と同じ意味)
		const float _forward = DecideForward(a_sense, _profile);
		const bool _isHolding = UpdateStrafe(_profile, a_dt);
		const float _side = _isHolding ? 0.0f : m_strafeSign * _p.strafeThrottle * _profile.strafeScale;
		const float _up = DecideUp(a_sense, _profile);
		_order.move = { _side, _up, _isHolding ? 0.0f : _forward };

		// 攻め : ブースト・銃・ミサイル
		DecideBoost(a_sense, _profile, _isHolding, a_dt, _order);
		DecideGun(_profile, _distance, _desiredYaw, a_dt, _order);
		DecideMissile(_profile, _distance, a_dt, _order);

		return _order;
	}

	//======================================================================================
	// 行動パターンの抽選
	// 一定時間ごとに「今回はどう戦うか」を引き直す。
	// 切り替えた瞬間は横の向きも選び直して、前のパターンの流れを引きずらせない。
	//======================================================================================
	void HumanoidBossBrain::UpdatePattern(float a_dt)
	{
		const HumanoidBossParams& _p = m_params;

		m_patternTimer -= a_dt;
		if (m_patternTimer <= 0.0f)
		{
			m_pattern      = PickPattern(m_pattern);
			m_patternTimer = NextInterval(_p.patternDuration, _p.patternDurationRand);

			m_strafeSign      = Math::Random::Sign();
			m_strafeTimer     = 0.0f;
			m_strafeHoldTimer = 0.0f;	// 前のパターンの静止は引きずらない
		}
	}

	//======================================================================================
	// 狙点(偏差撃ち)
	// 弾が届くまでの時間だけ相手の未来位置を読む。弾速は手の武器から(武器ごとに変わるため)。
	//======================================================================================
	void HumanoidBossBrain::DecideAim(const HumanoidBossSense& a_sense, float a_dt, HumanoidBossOrder& a_order, float& a_outDistance, float& a_outDesiredYaw)
	{
		const HumanoidBossParams& _p = m_params;

		Math::Vector3 _aimPos = a_sense.targetPos;
		_aimPos.y += _p.aimOffsetY;

		const float _distance = (_aimPos - a_sense.selfPos).Length();
		m_distance = _distance;

		if (a_sense.bulletSpeed > 0.0f && _p.aimLeadScale > 0.0f)
		{
			const float _leadTime = (_distance / a_sense.bulletSpeed) * _p.aimLeadScale;
			_aimPos += a_sense.targetVel * _leadTime;
		}

		// 狙いの向き。潰れたら今向いている方向のままにする
		Math::Vector3 _aimDir = _aimPos - a_sense.selfPos;
		const float   _aimLenSq = _aimDir.LengthSquared();
		if (_aimLenSq > 1e-6f) _aimDir /= std::sqrt(_aimLenSq);
		else                   _aimDir = { 0.0f, 0.0f, 1.0f };

		// カメラのレイ(AimTargetSystem)の代わりに自分で決める。
		// AttachmentDispatchSystem が銃へ配り、撃ち方のシステムが狙点へ撃つ
		a_order.isAimValid = true;
		a_order.aimPos     = _aimPos;
		a_order.aimDir     = _aimDir;

		// 視点角を狙点へ寄せる
		// 左手系 +Z 前方なので Yaw = atan2(x, z)。Pitch は上向きが正
		// (AdditivePoseSystem が符号を反転して使う側の規約に合わせている)。
		const float _desiredYaw   = DirectX::XMConvertToDegrees(std::atan2(_aimDir.x, _aimDir.z));
		const float _pitchLimit   = std::min(_p.maxPitchDeg, a_sense.lookMaxPitch);
		const float _desiredPitch = std::clamp(
			DirectX::XMConvertToDegrees(std::asin(std::clamp(_aimDir.y, -1.0f, 1.0f))),
			-_pitchLimit, _pitchLimit);

		a_order.lookYaw   = MoveTowardDeg(a_sense.lookYaw, _desiredYaw, _p.turnSpeedDeg * a_dt);
		a_order.lookPitch = MoveTowardDeg(a_sense.lookPitch, _desiredPitch, _p.pitchSpeedDeg * a_dt);
		a_order.lookPitch = std::clamp(a_order.lookPitch, -a_sense.lookMaxPitch, a_sense.lookMaxPitch);

		a_outDistance = _distance;
		a_outDesiredYaw = _desiredYaw;
	}

	//======================================================================================
	// 前後 : 間合いを幅で保つ
	// 高さは別に見るので、前後の判断は水平距離で行う。
	// 3D距離で見ると、真上に居るだけで「近すぎる」と判断してしまう。
	//======================================================================================
	float HumanoidBossBrain::DecideForward(const HumanoidBossSense& a_sense, const PatternProfile& a_profile)
	{
		const HumanoidBossParams& _p = m_params;

		Math::Vector3 _flat = a_sense.targetPos - a_sense.selfPos;
		_flat.y = 0.0f;
		const float _horizontalDist = _flat.Length();

		const float _margin = _p.keepMargin * a_profile.marginScale;
		const float _far    = a_profile.distance + _margin;
		const float _near   = std::max(a_profile.distance - _margin, 0.0f);

		float _forward = 0.0f;
		if (_horizontalDist > _far)
		{
			_forward   = _p.approachThrottle;
			m_maneuver = EHumanoidBossManeuver::Approach;
		}
		else if (_horizontalDist < _near)
		{
			_forward   = -_p.backThrottle;
			m_maneuver = EHumanoidBossManeuver::Back;
		}
		else
		{
			m_maneuver = EHumanoidBossManeuver::Keep;
		}


		return _forward;
	}

	//======================================================================================
	// 横 : 一定時間ごとに向きを切り替えて流し続ける
	// 切り返しの間隔はパターン任せ。回り込み(Orbit)は長く、
	// 詰め(Rush)は真っ直ぐ行きたいので実質切り返さない。
	//======================================================================================
	bool HumanoidBossBrain::UpdateStrafe(const PatternProfile& a_profile, float a_dt)
	{
		const HumanoidBossParams& _p = m_params;

		m_strafeHoldTimer = std::max(m_strafeHoldTimer - a_dt, 0.0f);

		m_strafeTimer -= a_dt;
		if (m_strafeTimer <= 0.0f)
		{
			// たまに同じ向きへ続けて、切り返しの周期を読ませない
			if (Math::Random::Bool()) m_strafeSign = -m_strafeSign;
			if (m_strafeSign == 0.0f) m_strafeSign = 1.0f;

			m_strafeTimer = NextInterval(_p.strafeInterval * a_profile.strafeIntervalScale, _p.strafeIntervalRand);

			//------------------------------------------------------
			// 折り返しの瞬間だけ足を止める
			//------------------------------------------------------
			// 折り返しは元々速度が乗っていない場所なので、ここで止めれば
			// 動きとして不自然にならず、狙える隙になる。
			// 毎回止まると読まれるので、止まるかどうかも時間も抽選する。
			//------------------------------------------------------
			if (a_profile.canHold && Math::Random::Chance(_p.strafeHoldChance))
			{
				const float _minTime = std::max(_p.strafeHoldTimeMin, 0.0f);
				const float _maxTime = std::max(_p.strafeHoldTimeMax, _minTime);

				m_strafeHoldTimer = Math::Random::Float(_minTime, _maxTime);

				// 止まっている間に次の切り返しが来ないよう、待ち時間を積んでおく
				m_strafeTimer += m_strafeHoldTimer;
			}
		}

		// 止まっている間は横にも前後にも動かない(高度だけは保つ)
		const bool _isHolding = (m_strafeHoldTimer > 0.0f);
		if (_isHolding) m_maneuver = EHumanoidBossManeuver::Hold;

		return _isHolding;
	}

	//======================================================================================
	// 上下 : パターンが決めた高さに居座る
	// ずれの大きさに比例させる。段階的に ±1 を入れると、境界で
	// 上昇と降下を往復して細かく震えてしまう。
	//======================================================================================
	float HumanoidBossBrain::DecideUp(const HumanoidBossSense& a_sense, const PatternProfile& a_profile)
	{
		const HumanoidBossParams& _p = m_params;

		const float _heightError = (a_sense.targetPos.y + a_profile.height) - a_sense.selfPos.y;

		float _up = 0.0f;
		if (std::fabs(_heightError) > _p.heightMargin)
		{
			const float _range = std::max(_p.heightMargin, 0.01f);
			_up = std::clamp(_heightError / (_range * 2.0f), -1.0f, 1.0f) * _p.verticalThrottle;
		}

		// 地面に着いている間は下へ押し込まない。
		// ブーストの向きは正規化されるので、下向き成分を入れたぶんだけ水平の推力が削られ、
		// 地面より下を目標にする低空パターン(LowGround)で横へ動けなくなってしまう
		if (_up < 0.0f && a_sense.isGrounded) _up = 0.0f;

		return _up;
	}

	//======================================================================================
	// ブースト
	// 余力があるうちは吹かしっぱなしで飛び回り、間隔ごとに単押しを
	// 混ぜてクイックブーストをかける。残量が予備を切ったら休んで回復させる。
	// 静止中は吹かさない(吹かしたままだと止まれない)。
	//======================================================================================
	void HumanoidBossBrain::DecideBoost(const HumanoidBossSense& a_sense, const PatternProfile& a_profile, bool a_isHolding, float a_dt, HumanoidBossOrder& a_order)
	{
		const HumanoidBossParams& _p = m_params;

		const bool _canBoost =
			!a_isHolding &&
			a_sense.boostFuel > (a_sense.boostFuelPerUse + _p.boostFuelReserve);

		a_order.isBoost = _canBoost;

		m_dashTimer -= a_dt;
		if (m_dashTimer <= 0.0f)
		{
			if (_canBoost) a_order.isBoostTrigger = true;

			// 頻度もパターン任せ。詰めや回り込みでは短くして踏み込みを増やす
			m_dashTimer = NextInterval(_p.dashInterval * a_profile.dashIntervalScale, _p.dashIntervalRand);
		}
	}

	//======================================================================================
	// 銃 : 撃つ/休むを交互に。正面に入っていない間は撃たない
	//======================================================================================
	void HumanoidBossBrain::DecideGun(const PatternProfile& a_profile, float a_distance, float a_desiredYaw, float a_dt, HumanoidBossOrder& a_order)
	{
		const HumanoidBossParams& _p = m_params;

		m_gunTimer -= a_dt;
		if (m_gunTimer <= 0.0f)
		{
			m_isGunActive = !m_isGunActive;
			m_gunTimer    = std::max(m_isGunActive ? _p.gunBurstTime : _p.gunRestTime, 0.05f);
		}

		// 旋回が追いついていない間に撃つと明後日へ飛ぶので、正面に入るまで待つ
		const bool _isInCone = std::fabs(WrapDeg180(a_desiredYaw - a_order.lookYaw)) <= _p.gunConeDeg;

		// 撃ち始める距離もパターン任せ。離脱中(Retreat)は届かないので撃たない
		const float _gunRange = _p.gunRange * a_profile.gunRangeScale;

		// 左右の区別は付けない。ボスは両手ぶんの武器を同じリズムで撃つ
		a_order.isShoot = m_isGunActive && _isInCone && (a_distance <= _gunRange);
	}

	//======================================================================================
	// ミサイル : 間隔ごとに一斉射を頼む
	// 射程外の間はタイマーを 0 で止めておき、入った瞬間に撃たせる。
	//======================================================================================
	void HumanoidBossBrain::DecideMissile(const PatternProfile& a_profile, float a_distance, float a_dt, HumanoidBossOrder& a_order)
	{
		const HumanoidBossParams& _p = m_params;

		if (m_missileTimer > 0.0f)
		{
			m_missileTimer = std::max(m_missileTimer - a_dt, 0.0f);
		}

		if (m_missileTimer <= 0.0f && a_distance <= _p.missileRange)
		{
			a_order.isMissileRequest = true;

			// 上を取ったときや離脱中はミサイル主体にしたいので、間隔もパターン任せ
			m_missileTimer = NextInterval(_p.missileInterval * a_profile.missileIntervalScale, _p.missileIntervalRand);
		}
	}

	//======================================================================================
	// 行動パターンの中身
	//--------------------------------------------------------------------------------------
	// パターンが差し替えるのは「どこに居たいか」と癖だけ。移動そのものの手順は
	// パターンによらず共通なので、ここでは目標と倍率を返すだけにしてある。
	//======================================================================================
	HumanoidBossBrain::PatternProfile HumanoidBossBrain::MakeProfile(EHumanoidBossPattern a_pattern) const
	{
		const HumanoidBossParams& _p = m_params;

		switch (a_pattern)
		{
		case EHumanoidBossPattern::Rush:
			// 懐へ飛び込む。横へ逃げずに真っ直ぐ詰めたいので切り返しは長め、
			// 代わりにクイックブーストを頻繁に入れて直線的に見せない。
			// 止まらない : 飛び込むこと自体が狙いなので、途中で足を止めると意味が無くなる
			return { _p.rushDistance, 0.5f, _p.rushHeight, 0.6f, 1.5f, 0.45f, 1.0f, 1.0f, false };

		case EHumanoidBossPattern::HighGround:
			// 上を取って撃ち下ろす。距離は少し詰めて、ミサイルを多めに撒く
			return { _p.keepDistance * 0.8f, 1.0f, _p.highGroundHeight, 1.0f, 1.0f, 0.8f, 1.0f, 0.5f, true };

		case EHumanoidBossPattern::LowGround:
			// 低く潜り込んで撃ち上げる。横の動きを強めて的を絞らせない
			return { _p.keepDistance * 0.7f, 1.0f, _p.lowGroundHeight, 1.3f, 0.8f, 0.7f, 1.0f, 1.0f, true };

		case EHumanoidBossPattern::Orbit:
			// 間合いを保ったまま同じ向きへ回り込む。切り返しをほとんど挟まない
			return { _p.keepDistance, 1.0f, _p.keepHeight, _p.orbitStrafeScale, 3.0f, 0.6f, 1.0f, 1.0f, true };

		case EHumanoidBossPattern::Retreat:
			// 大きく離れてミサイル主体。銃は届かない距離なので撃たせない。
			// 止まらない : 距離を取るための動きなので、途中で止まると離れきれない
			return { _p.retreatDistance, 1.5f, _p.keepHeight + 8.0f, 0.8f, 1.2f, 1.2f, 0.5f, 0.5f, false };

		case EHumanoidBossPattern::Standoff:
		default:
			return { _p.keepDistance, 1.0f, _p.keepHeight, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, true };
		}
	}

	//======================================================================================
	// 行動パターンの抽選
	//--------------------------------------------------------------------------------------
	// 重みつきのくじ引き。まず「今と違うパターン」だけで引き、そこで引けなければ
	// (重みが1つしか立っていない等)全体から引き直す。
	// 同じパターンが連続すると、詰めてくると分かった状態がそのまま続いてしまうため。
	//======================================================================================
	EHumanoidBossPattern HumanoidBossBrain::PickPattern(EHumanoidBossPattern a_current) const
	{
		constexpr int COUNT = static_cast<int>(EHumanoidBossPattern::Max);

		const float _weights[COUNT] =
		{
			m_params.weightStandoff,
			m_params.weightRush,
			m_params.weightHighGround,
			m_params.weightLowGround,
			m_params.weightOrbit,
			m_params.weightRetreat,
		};

		for (int _pass = 0; _pass < 2; ++_pass)
		{
			// _pass == 0 : 今のパターンを除いて引く / _pass == 1 : 全部から引く
			const bool _isExcludeCurrent = (_pass == 0);

			float _total = 0.0f;
			for (int _i = 0; _i < COUNT; ++_i)
			{
				if (_weights[_i] <= 0.0f) continue;
				if (_isExcludeCurrent && _i == static_cast<int>(a_current)) continue;

				_total += _weights[_i];
			}
			if (_total <= 0.0f) continue;

			float _roll = Math::Random::Float(0.0f, _total);

			for (int _i = 0; _i < COUNT; ++_i)
			{
				if (_weights[_i] <= 0.0f) continue;
				if (_isExcludeCurrent && _i == static_cast<int>(a_current)) continue;

				_roll -= _weights[_i];
				if (_roll <= 0.0f) return static_cast<EHumanoidBossPattern>(_i);
			}
		}

		// 重みが全部 0。動きが止まらないよう既定へ倒す
		return EHumanoidBossPattern::Standoff;
	}

	//======================================================================================
	// 保存
	//======================================================================================
	void HumanoidBossBrain::Archive(Engine::Persistence::Archive& a_ar)
	{
		HumanoidBossParams& _p = m_params;

		a_ar.Field("keepDistance", _p.keepDistance);
		a_ar.Field("keepMargin", _p.keepMargin);
		a_ar.Field("keepHeight", _p.keepHeight);
		a_ar.Field("heightMargin", _p.heightMargin);

		a_ar.Field("patternDuration", _p.patternDuration);
		a_ar.Field("patternDurationRand", _p.patternDurationRand);
		a_ar.Field("rushDistance", _p.rushDistance);
		a_ar.Field("rushHeight", _p.rushHeight);
		a_ar.Field("highGroundHeight", _p.highGroundHeight);
		a_ar.Field("lowGroundHeight", _p.lowGroundHeight);
		a_ar.Field("retreatDistance", _p.retreatDistance);
		a_ar.Field("orbitStrafeScale", _p.orbitStrafeScale);

		a_ar.Field("weightStandoff", _p.weightStandoff);
		a_ar.Field("weightRush", _p.weightRush);
		a_ar.Field("weightHighGround", _p.weightHighGround);
		a_ar.Field("weightLowGround", _p.weightLowGround);
		a_ar.Field("weightOrbit", _p.weightOrbit);
		a_ar.Field("weightRetreat", _p.weightRetreat);

		a_ar.Field("turnSpeedDeg", _p.turnSpeedDeg);
		a_ar.Field("pitchSpeedDeg", _p.pitchSpeedDeg);
		a_ar.Field("maxPitchDeg", _p.maxPitchDeg);

		a_ar.Field("strafeInterval", _p.strafeInterval);
		a_ar.Field("strafeIntervalRand", _p.strafeIntervalRand);
		a_ar.Field("strafeThrottle", _p.strafeThrottle);
		a_ar.Field("strafeHoldChance", _p.strafeHoldChance);
		a_ar.Field("strafeHoldTimeMin", _p.strafeHoldTimeMin);
		a_ar.Field("strafeHoldTimeMax", _p.strafeHoldTimeMax);
		a_ar.Field("approachThrottle", _p.approachThrottle);
		a_ar.Field("backThrottle", _p.backThrottle);
		a_ar.Field("verticalThrottle", _p.verticalThrottle);

		a_ar.Field("boostFuelReserve", _p.boostFuelReserve);
		a_ar.Field("dashInterval", _p.dashInterval);
		a_ar.Field("dashIntervalRand", _p.dashIntervalRand);

		a_ar.Field("gunRange", _p.gunRange);
		a_ar.Field("gunConeDeg", _p.gunConeDeg);
		a_ar.Field("gunBurstTime", _p.gunBurstTime);
		a_ar.Field("gunRestTime", _p.gunRestTime);

		a_ar.Field("aimOffsetY", _p.aimOffsetY);
		a_ar.Field("aimLeadScale", _p.aimLeadScale);

		a_ar.Field("missileRange", _p.missileRange);
		a_ar.Field("missileInterval", _p.missileInterval);
		a_ar.Field("missileIntervalRand", _p.missileIntervalRand);
	}

	//======================================================================================
	// エディター
	//======================================================================================
	void HumanoidBossBrain::DrawInspector()
	{
		HumanoidBossParams& _p = m_params;

		Engine::EditorField::Header("間合い(Standoff)");
		Engine::EditorField::Field("保ちたい間合い", _p.keepDistance, 0.5f, 0.0f);
		Engine::EditorField::Field("間合いの幅", _p.keepMargin, 0.1f, 0.0f);
		Engine::EditorField::Field("相手からの高さ", _p.keepHeight, 0.1f);
		Engine::EditorField::Field("高さの幅", _p.heightMargin, 0.1f, 0.0f);

		Engine::EditorField::Header("行動パターン");
		Engine::EditorField::Field("続ける時間", _p.patternDuration, 0.1f, 0.0f);
		Engine::EditorField::Field("続ける時間の揺らぎ", _p.patternDurationRand, 0.1f, 0.0f);
		Engine::EditorField::Field("Rush の間合い", _p.rushDistance, 0.5f, 0.0f);
		Engine::EditorField::Field("Rush の高さ", _p.rushHeight, 0.1f);
		Engine::EditorField::Field("HighGround の高さ", _p.highGroundHeight, 0.5f);
		Engine::EditorField::Field("LowGround の高さ", _p.lowGroundHeight, 0.5f);
		Engine::EditorField::Field("Retreat の間合い", _p.retreatDistance, 0.5f, 0.0f);
		Engine::EditorField::Field("Orbit の横の強さ", _p.orbitStrafeScale, 0.05f, 0.0f, 3.0f);

		Engine::EditorField::HelpText("抽選の重み(0 で出ない)");
		Engine::EditorField::Field("重み : Standoff", _p.weightStandoff, 0.1f, 0.0f);
		Engine::EditorField::Field("重み : Rush", _p.weightRush, 0.1f, 0.0f);
		Engine::EditorField::Field("重み : HighGround", _p.weightHighGround, 0.1f, 0.0f);
		Engine::EditorField::Field("重み : LowGround", _p.weightLowGround, 0.1f, 0.0f);
		Engine::EditorField::Field("重み : Orbit", _p.weightOrbit, 0.1f, 0.0f);
		Engine::EditorField::Field("重み : Retreat", _p.weightRetreat, 0.1f, 0.0f);

		Engine::EditorField::Header("旋回");
		Engine::EditorField::Field("水平の旋回速度", _p.turnSpeedDeg, 1.0f, 0.0f);
		Engine::EditorField::Field("上下の旋回速度", _p.pitchSpeedDeg, 1.0f, 0.0f);
		Engine::EditorField::Field("上下の限界", _p.maxPitchDeg, 1.0f, 0.0f, 89.0f);

		Engine::EditorField::Header("機動");
		Engine::EditorField::Field("横の切り返し間隔", _p.strafeInterval, 0.05f, 0.0f);
		Engine::EditorField::Field("切り返し間隔の揺らぎ", _p.strafeIntervalRand, 0.05f, 0.0f);
		Engine::EditorField::Field("横のスロットル", _p.strafeThrottle, 0.01f, 0.0f, 1.0f);

		Engine::EditorField::HelpText("切り返しで足を止める");
		Engine::EditorField::Field("止まる確率", _p.strafeHoldChance, 0.01f, 0.0f, 1.0f);
		if (Engine::EditorField::Field("止まる時間(下限)", _p.strafeHoldTimeMin, 0.05f, 0.0f))
		{
			if (_p.strafeHoldTimeMax < _p.strafeHoldTimeMin) _p.strafeHoldTimeMax = _p.strafeHoldTimeMin;
		}
		if (Engine::EditorField::Field("止まる時間(上限)", _p.strafeHoldTimeMax, 0.05f, 0.0f))
		{
			if (_p.strafeHoldTimeMax < _p.strafeHoldTimeMin) _p.strafeHoldTimeMin = _p.strafeHoldTimeMax;
		}
		Engine::EditorField::Field("詰めるスロットル", _p.approachThrottle, 0.01f, 0.0f, 1.0f);
		Engine::EditorField::Field("下がるスロットル", _p.backThrottle, 0.01f, 0.0f, 1.0f);
		Engine::EditorField::Field("上下のスロットル", _p.verticalThrottle, 0.01f, 0.0f, 1.0f);
		Engine::EditorField::Field("ブーストの予備", _p.boostFuelReserve, 0.5f, 0.0f);
		Engine::EditorField::Field("クイックブーストの間隔", _p.dashInterval, 0.05f, 0.0f);
		Engine::EditorField::Field("クイックブーストの揺らぎ", _p.dashIntervalRand, 0.05f, 0.0f);

		Engine::EditorField::Header("銃");
		Engine::EditorField::Field("撃ち始める距離", _p.gunRange, 1.0f, 0.0f);
		Engine::EditorField::Field("撃つ正面の角度", _p.gunConeDeg, 1.0f, 0.0f, 180.0f);
		Engine::EditorField::Field("撃ち続ける時間", _p.gunBurstTime, 0.05f, 0.0f);
		Engine::EditorField::Field("休む時間", _p.gunRestTime, 0.05f, 0.0f);

		Engine::EditorField::Header("狙い");
		Engine::EditorField::Field("狙点の高さ", _p.aimOffsetY, 0.05f);
		Engine::EditorField::Field("偏差撃ちの強さ", _p.aimLeadScale, 0.05f, 0.0f, 3.0f);

		Engine::EditorField::Header("ミサイル");
		Engine::EditorField::Field("一斉射の距離", _p.missileRange, 1.0f, 0.0f);
		Engine::EditorField::Field("一斉射の間隔", _p.missileInterval, 0.1f, 0.0f);
		Engine::EditorField::Field("間隔の揺らぎ", _p.missileIntervalRand, 0.1f, 0.0f);
		Engine::EditorField::HelpText("弾数・散らし角は肩の武器の MissileFireComponent");

		//==================================================================================
		// 今の状態(毎フレーム上書きされるので表示のみ)
		//==================================================================================
		static const char* PATTERN_NAME[] = { "Standoff", "Rush", "HighGround", "LowGround", "Orbit", "Retreat" };
		static const char* MANEUVER_NAME[] = { "Wait", "Approach", "Keep", "Back", "Hold" };

		Engine::EditorField::Header("今の状態");
		Engine::EditorField::Value("Pattern", "%s (next %.2f s)", PATTERN_NAME[static_cast<int>(m_pattern)], m_patternTimer);
		Engine::EditorField::Value("Maneuver", "%s", MANEUVER_NAME[static_cast<int>(m_maneuver)]);
		Engine::EditorField::Value("Distance", "%.2f m", m_distance);
		Engine::EditorField::Value("Strafe", "%+.0f (next %.2f s)", m_strafeSign, m_strafeTimer);
		Engine::EditorField::Value("Hold", "%.2f s", m_strafeHoldTimer);
		Engine::EditorField::Value("Gun", "%s (next %.2f s)", m_isGunActive ? "fire" : "rest", m_gunTimer);
		Engine::EditorField::Value("Missile", "next %.2f s", m_missileTimer);
	}
}
