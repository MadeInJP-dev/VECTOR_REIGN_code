#pragma once

namespace Engine::Persistence
{
	class Archive;
}

namespace App::Object
{
	// ボスの機動フェーズ(表示用。判断は毎フレーム距離から決め直す)
	enum class EHumanoidBossManeuver : int
	{
		Wait = 0,	// 戦闘開始を待っている
		Approach,	// 間合いより遠い : 詰める
		Keep,		// 間合いの内   : 横に流しながら撃ち合う
		Back,		// 近すぎる     : 下がる
		Hold,		// 横の切り返しで足を止めている(撃たれてもよい隙)
	};

	//==========================================================================================
	// ボスの行動パターン
	//
	// 一定時間ごとに重み付きの抽選で選び直す「今回はどう戦うか」。
	// パターンが決めるのは “どこに居たいか” だけで、そこへ行く手順(間合いを保つ・横へ流す・
	// 高度を合わせる)はパターンによらず共通。位置取りの目標を差し替えるだけで
	// 「詰めてくる」「上を取る」「下から来る」が出せる。
	//
	// 同じパターンが連続しないように選ぶので、待ち構えていると読みが外れる。
	//==========================================================================================
	enum class EHumanoidBossPattern : int
	{
		Standoff = 0,	// 既定の間合いで正面から撃ち合う
		Rush,			// 懐まで一気に詰める
		HighGround,		// 大きく上を取って撃ち下ろす
		LowGround,		// 低く潜り込んで撃ち上げる
		Orbit,			// 間合いを保ったまま同じ向きへ回り込む
		Retreat,		// 大きく離れてミサイル主体で削る

		Max				// 抽選で回すための番兵(パターン数)
	};

	/// <summary>
	/// 調整値(保存する)
	///
	/// 保存キーは保存済みのシーンと合わせてあるので変えないこと。
	/// </summary>
	struct HumanoidBossParams
	{
		// ---- 間合い ----
		// 保ちたい距離を1点ではなく幅で持つ。境界ちょうどを狙うと詰める/下がるを
		// 毎フレーム往復してしまうため(ザコの keepMargin と同じ考え)。
		// ここは Standoff(既定)の値で、行動パターンごとに差し替わる。
		float keepDistance = 45.0f;		// 保ちたい間合い(m)
		float keepMargin   = 12.0f;		// その許容幅(±m)。この中では前後に動かない
		float keepHeight   = 10.0f;		// プレイヤーからどれだけ上に居たいか(m)
		float heightMargin = 3.0f;		// 高さの許容幅(±m)

		// ---- 行動パターン ----
		float patternDuration     = 4.0f;	// 1つのパターンを続ける時間(秒)
		float patternDurationRand = 1.5f;	// その揺らぎ(±秒)

		float rushDistance     = 12.0f;		// Rush       : 詰める間合い(m)
		float rushHeight       = 3.0f;		// Rush       : そのときの高さ(相手から±m)
		float highGroundHeight = 35.0f;		// HighGround : 相手からどれだけ上へ(m)
		float lowGroundHeight  = -8.0f;		// LowGround  : 相手からどれだけ下へ(m。負で下)
		float retreatDistance  = 90.0f;		// Retreat    : 離れる間合い(m)
		float orbitStrafeScale = 1.2f;		// Orbit      : 横移動の強さ倍率

		// 抽選の重み。0 にするとそのパターンは出なくなる。
		// 「1つだけ 0 以外」にすれば、そのパターンだけで戦わせて動きを確認できる。
		float weightStandoff   = 3.0f;
		float weightRush       = 2.0f;
		float weightHighGround = 2.0f;
		float weightLowGround  = 1.5f;
		float weightOrbit      = 2.0f;
		float weightRetreat    = 1.0f;

		// ---- 旋回 ----
		float turnSpeedDeg  = 220.0f;	// 視点の水平旋回速度(度/秒)
		float pitchSpeedDeg = 160.0f;	// 視点の上下旋回速度(度/秒)
		float maxPitchDeg   = 60.0f;	// 見上げ/見下ろしの限界(±度)

		// ---- 機動 ----
		// スロットルは移動入力の大きさ(0..1)。実速度は MovementParamsComponent.moveSpeed と
		// BoostParamsComponent.boostPower 側で決まる。
		float strafeInterval     = 1.4f;	// 横移動の向きを切り替える間隔(秒)
		float strafeIntervalRand = 0.8f;	// その揺らぎ(±秒)。同じ周期で往復すると読まれてしまう
		float strafeThrottle     = 1.0f;	// 横移動のスロットル(0..1)

		// ---- 切り返しの静止 ----
		// 撃ち合いの最中、横に振る動きの折り返しで足を止める。
		// 常に横へ流れ続けていると狙いを置く先が定まらず、当てるのがほぼ運になってしまうため、
		// 「止まっているあいだは狙って当てられる」という隙をこちらから作る。
		// 詰め(Rush)と離脱(Retreat)では止まらない(移動そのものが目的の動きなので)。
		float strafeHoldChance   = 0.5f;	// 折り返しで止まる確率(0..1)。0 で止まらない
		float strafeHoldTimeMin  = 1.0f;	// 止まっている時間の下限(秒)
		float strafeHoldTimeMax  = 2.0f;	// 止まっている時間の上限(秒)
		float approachThrottle   = 1.0f;	// 詰めるときのスロットル(0..1)
		float backThrottle       = 1.0f;	// 下がるときのスロットル(0..1)
		float verticalThrottle   = 1.0f;	// 上下移動のスロットル(0..1)

		float boostFuelReserve   = 12.0f;	// 残量がこれを下回ったらブーストを休む(0 なら切れるまで吹かす)
		float dashInterval       = 2.2f;	// クイックブースト(単押し)の間隔(秒)
		float dashIntervalRand   = 1.0f;	// その揺らぎ(±秒)

		// ---- 銃 ----
		float gunRange     = 120.0f;	// この距離まで詰めたら撃つ(m)
		float gunConeDeg   = 35.0f;		// 正面この角度に相手が入っていたら撃つ(度)
		float gunBurstTime = 1.6f;		// 撃ち続ける時間(秒)
		float gunRestTime  = 0.9f;		// 撃つのを休む時間(秒)

		// ---- 狙い ----
		float aimOffsetY   = 3.0f;		// 狙点を相手の原点から上へずらす量(m)。原点が足元のモデル用
		float aimLeadScale = 1.0f;		// 偏差撃ちの強さ。0 で置き撃ちなし、1 で弾速から求めた分だけ先を狙う

		// ---- ミサイル ----
		float missileRange        = 160.0f;	// この距離まで詰めたら一斉射する(m)
		float missileInterval     = 6.0f;	// 一斉射の間隔(秒)
		float missileIntervalRand = 2.0f;	// その揺らぎ(±秒)
	};

	/// <summary>判断に使う材料(コントローラーがワールドから集めて渡す)</summary>
	struct HumanoidBossSense
	{
		bool          hasTarget   = false;
		Math::Vector3 selfPos     = {};		// 自分の位置(ワールド)
		Math::Vector3 targetPos   = {};		// 相手の原点(ワールド)
		Math::Vector3 targetVel   = {};		// 相手の実速度(偏差撃ち用)
		float         targetDistance = 0.0f;	// 索敵が測った相手までの距離(待機中の表示用)
		float         bulletSpeed = 0.0f;	// 手の武器の弾速(0 なら偏差撃ちしない)

		float lookYaw      = 0.0f;			// 今の視点角(度)
		float lookPitch    = 0.0f;
		float lookMaxPitch = 89.0f;			// 視点角の上限(LookAngleComponent の設定)

		float boostFuel        = 0.0f;		// ブーストの残量
		float boostFuelPerUse  = 0.0f;		// 1回吹かすのに要る量(BoostParamsComponent.boostFuel)
		bool  isGrounded       = false;		// 足が地面に着いているか
	};

	/// <summary>判断の結果(プレイヤーの入力と同じ形。コントローラーがボスのコンポーネントへ書く)</summary>
	struct HumanoidBossOrder
	{
		float lookYaw   = 0.0f;				// 視点角(度)
		float lookPitch = 0.0f;
		Math::Vector3 move = {};			// 視点基準の移動入力(x=横 / y=上下 / z=前後)

		bool isBoost        = false;		// ブーストを吹かし続ける
		bool isBoostTrigger = false;		// クイックブースト(単押し)

		bool isShoot = false;				// 手の武器を撃つ(左右とも)
		bool isAimValid = false;			// 狙点が決まっているか
		Math::Vector3 aimPos = {};			// 狙点(偏差撃ち込み)
		Math::Vector3 aimDir = {};			// 狙いの向き

		bool isMissileRequest = false;		// ミサイルの一斉射を頼む
	};

	/// <summary>
	/// 人型ボスの頭脳 : 材料(HumanoidBossSense)から、プレイヤーの入力と同じ形の命令を作る
	/// </summary>
	/// <remarks>
	/// ワールドには触らない。読むのも書くのも持ち主の HumanoidBossController。
	///
	/// ・機動(アーマードコア/オメガフェニックス風)
	///     間合いは keepDistance ± keepMargin の幅で保つ。遠ければ詰め、近すぎれば下がり、
	///     幅の内では前後に動かない。その間ずっと横へ流し続け(strafe)、向きは相手に固定する。
	///     高さも keepHeight ± heightMargin で保つので、地面を歩かず空中に居座る。
	///     さらに dashInterval ごとにブーストの単押し(クイックブースト)を入れて、
	///     速度が一定にならないようにしている。
	/// ・行動パターン(EHumanoidBossPattern)が差し替えるのは “どこに居たいか” と癖だけ。
	/// ・偏差撃ち : 狙点は「弾が届く頃の相手の位置」。aimLeadScale = 0 で置き撃ちなし。
	/// </remarks>
	class HumanoidBossBrain
	{
	public:

		/// <summary>戦闘前の状態へ戻す(次に戦い始めた最初の判断でパターンを引き直す)</summary>
		void Reset();

		/// <summary>1フレームぶん考える</summary>
		/// <param name="a_isCombat">戦闘中か。false なら全部止めた命令を返す</param>
		HumanoidBossOrder Think(const HumanoidBossSense& a_sense, bool a_isCombat, float a_dt);

		/// <summary>死んだ : 撃つ番を下ろす</summary>
		void Stop() { m_isGunActive = false; }

		/// <summary>保存(キーは保存済みのシーンと合わせてある)</summary>
		void Archive(Engine::Persistence::Archive& a_ar);

		/// <summary>調整値と今の状態</summary>
		void DrawInspector();

	private:

		// パターンごとの「どこに居たいか」と癖
		struct PatternProfile
		{
			float distance;				// 保ちたい間合い(m)
			float marginScale;			// 間合いの許容幅の倍率(小さいほどきっちり詰める)
			float height;				// 相手からの高さ(m。負で下)
			float strafeScale;			// 横移動の強さ倍率
			float strafeIntervalScale;	// 切り返し間隔の倍率(大きいほど同じ向きへ流し続ける)
			float dashIntervalScale;	// クイックブースト間隔の倍率(小さいほど頻繁)
			float gunRangeScale;		// 銃を撃ち始める距離の倍率
			float missileIntervalScale;	// 一斉射の間隔の倍率(小さいほど多く撒く)
			bool  canHold;				// 横の切り返しで足を止めてよいか
		};

		PatternProfile MakeProfile(EHumanoidBossPattern a_pattern) const;

		// 重みつきの抽選。今と違うパターンを優先する
		EHumanoidBossPattern PickPattern(EHumanoidBossPattern a_current) const;

		// Think の段 : パターン → 狙い → 移動(前後・横・上下) → ブースト・銃・ミサイル
		void UpdatePattern(float a_dt);
		void DecideAim(const HumanoidBossSense& a_sense, float a_dt, HumanoidBossOrder& a_order, float& a_outDistance, float& a_outDesiredYaw);
		float DecideForward(const HumanoidBossSense& a_sense, const PatternProfile& a_profile);
		bool UpdateStrafe(const PatternProfile& a_profile, float a_dt);
		float DecideUp(const HumanoidBossSense& a_sense, const PatternProfile& a_profile);
		void DecideBoost(const HumanoidBossSense& a_sense, const PatternProfile& a_profile, bool a_isHolding, float a_dt, HumanoidBossOrder& a_order);
		void DecideGun(const PatternProfile& a_profile, float a_distance, float a_desiredYaw, float a_dt, HumanoidBossOrder& a_order);
		void DecideMissile(const PatternProfile& a_profile, float a_distance, float a_dt, HumanoidBossOrder& a_order);

	private:

		HumanoidBossParams m_params = {};

		// ---- 思考の状態(保存しない) ----
		EHumanoidBossManeuver m_maneuver = EHumanoidBossManeuver::Wait;	// 今の機動フェーズ(表示用)
		EHumanoidBossPattern  m_pattern  = EHumanoidBossPattern::Standoff;	// 今の行動パターン
		float m_patternTimer    = 0.0f;		// 次にパターンを選び直すまでの残り時間(秒)
		float m_strafeSign      = 1.0f;		// 横移動の向き(+1 / -1)
		float m_strafeTimer     = 0.0f;		// 次に横移動を切り替えるまでの残り時間(秒)
		float m_strafeHoldTimer = 0.0f;		// 足を止めている残り時間(秒)。0 なら動いている
		float m_dashTimer       = 0.0f;		// 次のクイックブーストまでの残り時間(秒)
		float m_gunTimer        = 0.0f;		// 撃つ/休むの残り時間(秒)
		bool  m_isGunActive     = false;	// 今は撃つ番か
		float m_missileTimer    = 0.0f;		// 次の一斉射までの残り時間(秒)
		float m_distance        = 0.0f;		// 相手までの距離(m。表示用)
	};
}
