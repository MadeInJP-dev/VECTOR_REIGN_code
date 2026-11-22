#pragma once

#include "Application/Object/UI/Core/UIBase.h"

namespace App::Object
{
	/// <summary>
	/// ゲージの伸び縮みの向き
	/// </summary>
	/// <remarks>
	/// 減ったぶんをどちら側から削るか。
	/// 動かさない場所をピボットにして、そこを固定したまま横幅を縮める。
	///
	/// ※ 値は保存されるので、増やすときは末尾へ足すこと
	/// </remarks>
	enum class EGaugeAnchor : uint32_t
	{
		Left,	// 左端を固定して右から減る
		Right,	// 右端を固定して左から減る
		Center,	// 中央を固定して両側から減る(中央から外へ伸びる)
		Bottom,	// 下端を固定して上から減る(縦のゲージ。縮めるのは高さ)
		Top,	// 上端を固定して下から減る(縦のゲージ。縮めるのは高さ)
	};

	/// <summary>
	/// 数値の出し方
	/// </summary>
	enum class EGaugeTextFormat : uint32_t
	{
		None,			// 出さない
		Value,			// 現在値だけ        (例 : 72)
		ValueAndMax,	// 現在値と最大値    (例 : 72/100)
		Percent,		// 割合              (例 : 72%)
	};

	/// <summary>
	/// 誰の値を出すか
	/// </summary>
	/// <remarks>
	/// 見るエンティティの決め方。実際に探すのは HUDGatherSystem で、
	/// 毎フレーム引き直すので、ロックが外れた・敵が消えた といった入れ替わりにそのまま追従する
	///
	/// ※ 値は保存されるので、増やすときは末尾へ足すこと
	/// </remarks>
	enum class EGaugeTarget : uint32_t
	{
		Manual,				// 相手を持たない(値は SetValue で入れる。Source も Manual にすること)
		Player,				// 操作しているプレイヤー
		LockedEnemy,		// プレイヤーがロックしている敵
		PlayerRightWeapon,	// プレイヤーの右手武器(オーバーヒート用)
		PlayerLeftWeapon,	// プレイヤーの左手武器(オーバーヒート用)
		PlayerRightShoulderWeapon,	// プレイヤーの右肩の武器(次を撃てるまでの間隔用)
		PlayerLeftShoulderWeapon,	// プレイヤーの左肩の武器(次を撃てるまでの間隔用)
	};

	/// <summary>
	/// 何の値を出すか
	/// </summary>
	/// <remarks>
	/// 対応するコンポーネントを持っていなければ、そのフレームは何も出さない。
	/// 「HPを出すゲージにロック中の敵を入れたが、その敵はHPを持っていない」
	/// といった組み合わせでも落ちないようにするため
	/// </remarks>
	enum class EGaugeSource : uint32_t
	{
		Manual,			// 外から SetValue で入れる(コンポーネントを見ない)
		Health,			// HealthComponent      : currentHealth / maxHealth
		BoostFuel,		// BoostStateComponent / BoostParamsComponent : currentFuel / maxFuel
		Overheat,		// WeaponOverHeatComponent : heat / limit
		ChargeDash,		// ChargeDashComponent  : chargeTimer / chargeTime
		Magazine,		// WeaponReloadComponent : 残弾 / 容量(リロード中は進み具合)。※ 保存値なので末尾に足すこと
		Altitude,		// 真下の地面までの高さ(m)。Player のときだけ取れる
		Speed,			// 実速度の速さ(km/h)。Player のときだけ取れる
		FireInterval,	// MissileFireComponent : 次を撃てるまでの溜まり具合(満タンで撃てる)
	};

	/// <summary>
	/// 残量ごとの色
	/// </summary>
	struct GaugeColorStop
	{
		float ratio = 0.0f;							// この残量(0〜1)のときの色
		Math::Color color = Engine::Color::WHITE;
	};

	/// <summary>
	/// テープ表示の設定 : 値に合わせて縦に流れる目盛り(高度計・速度計)
	/// </summary>
	/// <remarks>
	/// 中心が今の値。値が上がると目盛りは下へ流れ、下がると上へ流れる。
	/// 目盛りは飾り1つを位置だけ変えて何度も描く(飾りの OffsetPos.y は 0 にしておく)。
	/// 見える長さの両端は fadeLength かけて薄くして消す
	/// </remarks>
	struct GaugeTapeSettings
	{
		uint32_t minorDecorationId = 0;	// 細かい目盛りの飾り(Decoration::id)。0 でテープ表示を使わない
		uint32_t majorDecorationId = 0;	// 区切りの目盛りの飾り。0 なら細かい目盛りで描く
		float valueStep = 1.0f;			// 目盛り1つぶんの値
		int majorEvery = 5;				// 何目盛りごとに区切りの目盛りにするか。0 で区切らない
		float spacing = 8.0f;			// 目盛りの間隔(px)
		float length = 300.0f;			// 見える長さ(px)
		float fadeLength = 48.0f;		// 両端で薄くしていく長さ(px)
		float followRate = 12.0f;		// 流れる位置が実際の値へ寄る速さ(1/秒)。0 ですぐ合わせる
	};

	//======================================================================================
	// ゲージUI : HP / オーバーヒート / ブーストのエナジーなど
	//
	// 受け取るのは「現在値」と「最大値」の2つだけ。何の値かは知らない。
	// 入れるのは持っている側(SetValue)で、UIButton が SetOnClick で外から
	// ふるまいを差し込むのと同じ作り。
	//
	// ・Target / Source を選ぶと PlayerHUDResource から毎フレーム取る
	//     ワールドを直接は見ない。集めるのは HUDGatherSystem で、
	//     見る値を増やすときは EHUDGaugeKind と HUDGatherSystem へ足してから、ここの対応を足す。
	//
	// ・伸び縮みは飾り1つの横幅で表す
	//     選んだ飾り(番号で指す)の横幅へ残量を掛けて描く。
	//     残す側の端をピボットにするので、そこを固定したまま反対側から削れていく。
	//     Anchor を Bottom / Top にしたときだけ、横幅ではなく高さを縮める(縦のゲージ)。
	//     縮めるのは大きさだけで、枠の太さや位置のずれには掛からない。
	//
	// ・枠・背景・下地は同じUIへ飾りとして並べる
	//     配列順がそのまま重なり順なので、下地 → 中身 → 枠 の順に置けばよい。
	//
	// ・数値は Text の飾りへ流し込む
	//     置き場所は飾りの OffsetPos なので、ゲージの中でも脇でも好きな位置に置ける。
	//     文字を出すにはフォントの割り当てが要る。
	//
	// ・残量で色が変わる
	//     「この残量でこの色」を並べておくと、そのときの残量に応じた色が
	//     中身の飾りへ掛かる。なめらかに混ぜるか、しきい値でパッと切り替えるかを選べる。
	//
	// ・満タンになった瞬間に光らせる(IsFlashOnFull)
	//     中身を FullFlashColor から残量の色へ FullFlashTime かけて戻し、Pulse の演出を流す。
	//     チャージのように「溜まりきったら使える」ゲージの合図に使う。
	//     IsFlashOnUse を立てると、満タンから減った瞬間(撃った瞬間など)にも UseFlashColor で同じように光らせる。
	//
	// ・向きを反転する(IsInvertRatio)
	//     取った値を「最大 − 値」にして出す。熱のように溜まるほど悪い値を、
	//     「あとどれだけ使えるか」で見せたいときに使う(HUD のゲージは全部「長い = 使える」にそろえる)。
	//     数値の飾りにも反転した値が出る。Source が Manual のときは効かない。
	//
	// ・使えない間の点滅(IsBlinkWhenLocked)
	//     見ている値が「今は使えない」(オーバーヒートで撃てない間など)のとき、
	//     中身を LockedColor で点滅させ、枠いっぱいにも薄く同じ色を敷く。
	//
	// ・テープ表示(Tape の MinorDecoration を選ぶと有効)
	//     伸び縮みの代わりに、目盛りの飾りを値に合わせて縦に流して描く(高度計・速度計)。
	//     中身(FillDecoration)は 0 にしておく。数値の飾りはそのまま使える。
	//     最小値より下の目盛りは描かない。UI の回転は目盛りの流れる向きには掛からない
	//======================================================================================
	class UIGauge final : public UIBase
	{
	public:

		// 押されることのない HUD なので、カーソルへの反応を持たない
		UIGauge() {}

		//=======================================================================
		// 値
		//=======================================================================

		/// <summary>
		/// 表示する値を入れる
		/// </summary>
		/// <param name="a_current">現在値</param>
		/// <param name="a_max">最大値。最小値以下だと空として扱う</param>
		/// <param name="a_min">最小値(空のときの値)。数値の飾りには現在値がそのまま出る</param>
		/// <remarks>
		/// Source が Manual のときだけ効く。それ以外は毎フレーム上書きされる。
		/// 入れると「値がある」状態になる(ClearValue で消したものも戻る)
		/// </remarks>
		void SetValue(float a_current, float a_max, float a_min = 0.0f);

		/// <summary>
		/// このフレームは出す値が無いことにする
		/// </summary>
		/// <remarks>
		/// 相手が居ない・そのコンポーネントを持っていない、といったとき用。
		/// IsHideWhenNoValue なら描かず、切ってあれば最後に入れた値を出したままにする。
		/// 使えない状態(SetLocked)も外れる
		/// </remarks>
		void ClearValue();

		/// <summary>
		/// 見ている値が今は使えない状態か(オーバーヒートで撃てない間など)を入れる
		/// </summary>
		/// <param name="a_isLocked">使えない状態か。IsBlinkWhenLocked なら、その間は点滅する</param>
		void SetLocked(bool a_isLocked);

		// 残量(0〜1) : 最小値から最大値までのどこにいるか
		float GetRatio() const;

		//=======================================================================
		// オブジェクト
		//=======================================================================

		/// <summary>
		/// 更新処理 : カーソルの判定・飾りのアニメーションと、値の取り込み(Source が Manual でないとき)
		/// </summary>
		/// <param name="a_context">オブジェクトに配られるサービス</param>
		void Update(Engine::GameObject::ObjectContext& a_context) override;

		/// <summary>
		/// 事後更新 : 入った値から、ピボット・数値の文字・光・点滅・テープを進める
		/// </summary>
		/// <param name="a_context">オブジェクトに配られるサービス</param>
		/// <remarks>
		/// 全員の Update の後に回るので、値を入れる側(持ち主)とこのゲージのどちらが先に
		/// Update されても、同じフレームに入れた値で見せられる
		/// </remarks>
		void PostUpdate(Engine::GameObject::ObjectContext& a_context) override;

		// 描画処理 : 中身だけ横に縮めて描く
		void Draw(Engine::GameObject::ObjectContext& a_context) override;

		// アーカイブ
		void Archive(Engine::Persistence::Archive& a_ar, Engine::GameObject::ObjectContext& a_context) override;

		//=======================================================================
		// エディター用
		//=======================================================================

		// ヒエラルキー/インスペクター表示名
		const char* GetEditorName() const override { return "UIGauge"; }

		// インスペクター
		void DrawInspector(Engine::GameObject::ObjectContext& a_context) override;

	private:

		//-------------------------------------------------------------------
		// 値の取り込み
		//-------------------------------------------------------------------

		// 設定に沿って PlayerHUDResource から値を取る。取れたら true
		bool PickValue(Engine::GameObject::ObjectContext& a_context);

		// 残量に対応する色を出す
		Math::Color CalcGaugeColor(float a_ratio) const;

		// 数値を Text の飾りへ流し込む(変わったときだけ)
		void ApplyValueText();

		// 中身の飾りのピボットを、伸び縮みの向きへ合わせる
		void ApplyFillPivot();

		// 縦に縮めるか(Anchor が Bottom / Top)
		bool IsVerticalFill() const { return m_fillAnchor == EGaugeAnchor::Bottom || m_fillAnchor == EGaugeAnchor::Top; }

		// 表示する文字列を作る
		std::string MakeValueText() const;

		// 満タンになった瞬間・満タンから減った瞬間を見て光を入れ、時間を進める
		void UpdateFullFlash(float a_dt);

		// 使えない間の点滅の濃さ(0〜1)
		float CalcLockedBlink() const;

		//-------------------------------------------------------------------
		// テープ表示
		//-------------------------------------------------------------------

		/// <summary>テープ表示を使うか(細かい目盛りの飾りが選ばれているか)</summary>
		bool IsTape() const { return m_tape.minorDecorationId != 0; }

		/// <summary>流れる位置を実際の値へ寄せる</summary>
		/// <param name="a_dt">経過時間(秒)</param>
		void UpdateTapeValue(float a_dt);

		/// <summary>見えている範囲の目盛りを、値に合わせた位置へ描く</summary>
		/// <param name="a_context">描画に使うコンテキスト</param>
		/// <param name="a_minorIndex">細かい目盛りの飾りの添え字</param>
		/// <param name="a_majorIndex">区切りの目盛りの飾りの添え字(無ければ -1)</param>
		void DrawTape(Engine::GameObject::ObjectContext& a_context, int a_minorIndex, int a_majorIndex);

		/// <summary>テープ表示のインスペクター</summary>
		void DrawTapeInspector();

	private:

		//-------------------------------------------------------------------
		// 設定(保存される) : ゲージ
		//-------------------------------------------------------------------
		// 横幅を縮める飾りの番号(Decoration::id)。この飾りが「中身」になる。0 で無し
		uint32_t m_fillDecorationId = 0;

		// どちら側を固定して縮めるか
		// (UIBase のアンカー(置き場所)とは別物。名前を分けてあるのはそのため)
		EGaugeAnchor m_fillAnchor = EGaugeAnchor::Left;

		//-------------------------------------------------------------------
		// 設定(保存される) : 色
		//-------------------------------------------------------------------
		// 残量ごとの色。残量の小さい順に並べて持つ
		std::vector<GaugeColorStop> m_colorStopVec = {
			{ 0.0f, { 1.0f, 0.25f, 0.20f, 1.0f } },	// 空に近い : 赤
			{ 0.35f,{ 1.0f, 0.85f, 0.25f, 1.0f } },	// 半分以下 : 黄
			{ 0.70f,{ 0.35f,1.0f,  0.45f, 1.0f } },	// 十分     : 緑
		};

		// なめらかに混ぜるか。切ると、しきい値でパッと切り替わる
		bool m_isBlendColor = true;

		//-------------------------------------------------------------------
		// 設定(保存される) : 数値
		//-------------------------------------------------------------------
		// 数値を流し込む Text 飾りの番号(Decoration::id)。0 で無し
		uint32_t m_textDecorationId = 0;

		EGaugeTextFormat m_textFormat = EGaugeTextFormat::Value;

		// 小数点以下の桁数
		int m_decimals = 0;

		//-------------------------------------------------------------------
		// 設定(保存される) : どこから値を取るか
		//-------------------------------------------------------------------
		EGaugeTarget m_target = EGaugeTarget::Manual;
		EGaugeSource m_source = EGaugeSource::Manual;

		/// <summary>
		/// 値が取れないフレームは何も描かないか
		/// </summary>
		/// <remarks>
		/// ロックしていない・相手がそのコンポーネントを持っていない、といったとき用。
		/// 切ると最後に取れた値を出したままにする。
		///
		/// Visible ではなく描画だけを止めるのは、
		/// 進行役(HomeSequence など)が握っている出し入れと取り合いにならないようにするため
		/// </remarks>
		bool m_isHideWhenNoValue = true;

		/// <summary>
		/// 最大値の上書き。0 以下なら見ている値の最大をそのまま使う
		/// </summary>
		/// <remarks>
		/// 高度のように「どこまでを満タンとして見せたいか」が UI ごとに違う値向け。
		/// 超えたぶんは満タンで止まる(数値はそのまま出る)
		/// </remarks>
		float m_maxOverride = 0.0f;

		//-------------------------------------------------------------------
		// 設定(保存される) : 満タンになった瞬間の光
		//-------------------------------------------------------------------
		bool m_isFlashOnFull = false;							// 満タンになった瞬間に光らせるか
		float m_fullFlashTime = 0.35f;							// 光が残量の色へ戻るまでの秒数
		Math::Color m_fullFlashColor = Engine::Color::WHITE;	// 光った瞬間の中身の色

		//-------------------------------------------------------------------
		// 設定(保存される) : 向きと使えない間の点滅
		//-------------------------------------------------------------------
		bool m_isInvertRatio = false;									// 取った値を「最大 − 値」にして出すか
		bool m_isBlinkWhenLocked = false;								// 使えない間に点滅させるか
		Math::Color m_lockedColor = { 1.0f, 0.15f, 0.08f, 1.0f };		// 点滅の色
		float m_lockedBlinkInterval = 0.3f;								// 点滅の1周の秒数

		//-------------------------------------------------------------------
		// 設定(保存される) : 満タンから減った瞬間の光(撃った瞬間など)
		//-------------------------------------------------------------------
		bool m_isFlashOnUse = false;									// 満タンから減った瞬間に光らせるか
		Math::Color m_useFlashColor = { 1.0f, 0.6f, 0.25f, 1.0f };		// 光った瞬間の中身と下敷きの色

		//-------------------------------------------------------------------
		// 設定(保存される) : テープ表示
		//-------------------------------------------------------------------
		GaugeTapeSettings m_tape = {};

		//-------------------------------------------------------------------
		// 値(保存しない)
		//-------------------------------------------------------------------
		float m_current = 100.0f;
		float m_max = 100.0f;
		float m_min = 0.0f;		// 空のときの値(SetValue で入れる。範囲が 0 から始まらない数値の行用)

		// このフレームに値を取れたか
		bool m_hasValue = true;

		// 最後に流し込んだ文字列。変わったときだけ書き換える
		std::string m_appliedText = {};

		// 満タンの立ち上がりを見るための前フレームの状態と、光の残り時間
		bool m_wasFull = false;
		float m_fullFlashTimer = 0.0f;
		Math::Color m_flashColor = Engine::Color::WHITE;	// 今流している光の色(満タン / 減った で切り替わる)
		bool m_isUseFlash = false;							// 今流している光が「減った」側か(枠いっぱいに敷く)

		// 見ている値が使えない状態か(SetLocked か、PlayerHUDResource から取る)と、点滅の経過時間
		bool m_isLocked = false;
		float m_lockedTime = 0.0f;

		// テープの流れる位置(値)。実際の値へ followRate で寄せる
		float m_tapeValue = 0.0f;
		bool m_hasTapeValue = false;	// 一度でも値を受け取ったか(最初はすぐ合わせる)
	};
}
