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
	// 入れるのは持ち主(SetValue / SetLocked / ClearValue)で、UIButton が SetOnClick で外から
	// ふるまいを差し込むのと同じ作り。ゲージ自身はワールドもゲームの値も見ない。
	//
	// ・入れる側
	//     戦闘 HUD は BattleHUD(GUID でゲージを指し、PlayerHUDResource の値を毎フレーム入れる)。
	//     ロード画面は LoadingSequence、設定画面の数値の行は NumericMutate。
	//     熱を「残り」で出す・高度を何 m で満タンにする、といった見せ方も入れる側が決める。
	//
	// ・値に応じた処理は PostUpdate
	//     文字・ピボット・光・点滅・テープは全員の Update の後で進めるので、
	//     入れる側とゲージのどちらが先に Update されても、同じフレームの値で見せられる。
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
	// ・値が無いフレームは描かない(IsHideWhenNoValue)
	//     ClearValue されたフレーム(ロックしていない敵の HP など)は何も出さない。
	//
	// ・使えない間の点滅(IsBlinkWhenLocked)
	//     SetLocked(true) の間(オーバーヒートで撃てない間など)は、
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
		/// <remarks>入れると「値がある」状態になる(ClearValue で消したものも戻る)</remarks>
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
		// 見せ方
		//-------------------------------------------------------------------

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
		// 設定(保存される) : 値が無いとき
		//-------------------------------------------------------------------
		/// <summary>
		/// 値が無いフレーム(ClearValue されたフレーム)は何も描かないか
		/// </summary>
		/// <remarks>
		/// ロックしていない・相手がそのコンポーネントを持っていない、といったとき用。
		/// 切ると最後に入った値を出したままにする。
		///
		/// Visible ではなく描画だけを止めるのは、
		/// 進行役(HomeSequence など)が握っている出し入れと取り合いにならないようにするため
		/// </remarks>
		bool m_isHideWhenNoValue = true;

		//-------------------------------------------------------------------
		// 設定(保存される) : 満タンになった瞬間の光
		//-------------------------------------------------------------------
		bool m_isFlashOnFull = false;							// 満タンになった瞬間に光らせるか
		float m_fullFlashTime = 0.35f;							// 光が残量の色へ戻るまでの秒数
		Math::Color m_fullFlashColor = Engine::Color::WHITE;	// 光った瞬間の中身の色

		//-------------------------------------------------------------------
		// 設定(保存される) : 使えない間の点滅
		//-------------------------------------------------------------------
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

		// 値があるか(SetValue で立ち、ClearValue で落ちる)
		bool m_hasValue = true;

		// 最後に流し込んだ文字列。変わったときだけ書き換える
		std::string m_appliedText = {};

		// 満タンの立ち上がりを見るための前フレームの状態と、光の残り時間
		bool m_wasFull = false;
		float m_fullFlashTimer = 0.0f;
		Math::Color m_flashColor = Engine::Color::WHITE;	// 今流している光の色(満タン / 減った で切り替わる)
		bool m_isUseFlash = false;							// 今流している光が「減った」側か(枠いっぱいに敷く)

		// 見ている値が使えない状態か(SetLocked で入る)と、点滅の経過時間
		bool m_isLocked = false;
		float m_lockedTime = 0.0f;

		// テープの流れる位置(値)。実際の値へ followRate で寄せる
		float m_tapeValue = 0.0f;
		bool m_hasTapeValue = false;	// 一度でも値を受け取ったか(最初はすぐ合わせる)
	};
}
