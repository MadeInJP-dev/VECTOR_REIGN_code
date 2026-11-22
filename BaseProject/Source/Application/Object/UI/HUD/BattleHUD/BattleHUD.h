#pragma once

#include "Engine/GameObject/BaseObject/BaseObject.h"

namespace App::WorldResource
{
	struct HUDGaugeValue;
}

namespace App::Object
{
	//==========================================================================================
	// 戦闘 HUD : どのゲージに何の値を入れるかを決める
	//
	// 見た目(ゲージの置き場所・大きさ・飾り・色)はシーンに置いた UIGauge が持つ。
	// ここが持つのは「どのゲージに・どの値を・どう見せるか」だけで、毎フレーム各ゲージへ入れる。
	//
	//   値を集める   : HUDGatherSystem(ECS)が PlayerHUDResource へまとめる
	//   値を入れる   : BattleHUD(ここ)が Update で各ゲージへ SetValue / SetLocked / ClearValue
	//   見せる       : UIGauge が PostUpdate で文字・光・点滅・テープを進め、Draw で描く
	//
	// ・ゲージは GUID で指す(エディターで選ぶ)。子にしなくてよい。
	//   ゲージは値に応じた処理を PostUpdate で行うので、ここと前後どちらで Update されても同じに見える。
	// ・相手が居ない・そのコンポーネントを持っていない値(ロックしていない敵の HP など)は ClearValue する。
	//   ゲージの IsHideWhenNoValue が立っていれば、そのフレームは描かれない。
	// ・見せ方(熱は残りで出す・高度は何 m で満タンか)はここの定数で決める。
	//   HUD のゲージは全部「長い = 使える」にそろえる。
	//==========================================================================================
	class BattleHUD final : public Engine::GameObject::BaseObject
	{
	public:

		/// <summary>
		/// 開始処理 : 指しているゲージがシーンにあるかを確かめる(無ければ警告を出す)
		/// </summary>
		/// <param name="a_context">オブジェクトに配られるサービス</param>
		void Start(Engine::GameObject::ObjectContext& a_context) override;

		/// <summary>
		/// 更新処理 : PlayerHUDResource から値を引き、各ゲージへ入れる
		/// </summary>
		/// <param name="a_context">オブジェクトに配られるサービス</param>
		void Update(Engine::GameObject::ObjectContext& a_context) override;

		/// <summary>
		/// アーカイブ処理 : 各ゲージの GUID を読み書きする
		/// </summary>
		/// <param name="a_ar">読み書きするアーカイブ</param>
		/// <param name="a_context">オブジェクトに配られるサービス</param>
		void Archive(Engine::Persistence::Archive& a_ar, Engine::GameObject::ObjectContext& a_context) override;

		//=======================================================================
		// エディター用
		//=======================================================================

		/// <summary>
		/// ヒエラルキー/インスペクターの表示名
		/// </summary>
		const char* GetEditorName() const override { return "BattleHUD"; }

		/// <summary>
		/// インスペクター : 各ゲージをシーンの UIGauge から選ぶ
		/// </summary>
		/// <param name="a_context">オブジェクトに配られるサービス</param>
		void DrawInspector(Engine::GameObject::ObjectContext& a_context) override;

	private:

		//------------------------------------------------------------------------------
		// 見せ方
		//------------------------------------------------------------------------------

		/// <summary>
		/// 値の向き
		/// </summary>
		enum class EGaugeDirection : uint8_t
		{
			AsIs,		// そのまま出す(HP・燃料など、多いほど使える値)
			Remaining,	// 「最大 − 値」にして出す(熱など、溜まるほど使えない値を「あとどれだけ使えるか」で見せる)
		};

		// 高度ゲージを満タンにする高さ(m)。超えたぶんは満タンで止まる(数値はそのまま出る)
		static constexpr float ALTITUDE_DISPLAY_MAX = 60.0f;

		/// <summary>
		/// ゲージ1本へ値を入れる
		/// </summary>
		/// <param name="a_context">オブジェクトに配られるサービス(ゲージを引くのに使う)</param>
		/// <param name="a_gaugeGUID">入れる先のゲージ。未設定・見つからないなら何もしない</param>
		/// <param name="a_value">入れる値。isValid が立っていなければ ClearValue する</param>
		/// <param name="a_direction">値の向き</param>
		/// <param name="a_displayMax">満タンにする値。0 以下なら a_value の最大をそのまま使う</param>
		static void ApplyGauge(
			Engine::GameObject::ObjectContext& a_context,
			const Core::GUID& a_gaugeGUID,
			const WorldResource::HUDGaugeValue& a_value,
			EGaugeDirection a_direction = EGaugeDirection::AsIs,
			float a_displayMax = 0.0f);

	private:

		//------------------------------------------------------------------------------
		// 設定(保存される) : 値を入れる先のゲージ
		//------------------------------------------------------------------------------
		// 機体
		Core::GUID m_playerHealthGauge = {};		// AP(プレイヤーの HP)
		Core::GUID m_boostGauge = {};				// ブーストの燃料
		Core::GUID m_chargeDashGauge = {};			// チャージダッシュの溜まり具合

		// 手の武器 : 熱(残りで出す)
		Core::GUID m_rightWeaponHeatGauge = {};
		Core::GUID m_leftWeaponHeatGauge = {};

		// 肩の武器 : 次を撃てるまでの溜まり具合
		Core::GUID m_rightMissileGauge = {};
		Core::GUID m_leftMissileGauge = {};

		// 飛行 : テープ表示
		Core::GUID m_altitudeGauge = {};			// 真下の地面までの高さ(m)
		Core::GUID m_speedGauge = {};				// 速さ(km/h)

		// 相手
		Core::GUID m_lockedEnemyHealthGauge = {};	// ロック中の敵の HP。ロックしていない間は値なし
	};
}
