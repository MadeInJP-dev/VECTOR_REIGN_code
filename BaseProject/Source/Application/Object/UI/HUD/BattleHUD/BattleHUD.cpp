#include "BattleHUD.h"

#include "Engine/ECS/Schedule/SystemContext.h"	// ObjectContext が運ぶサービス群
#include "Engine/ECS/World/World.h"
#include "Engine/EditorField/EditorField.h"
#include "Engine/GameObject/ObjectManager/ObjectManager.h"

#include "Application/Object/ObjectPicker.h"
#include "Application/Object/UI/Widget/UIGauge/UIGauge.h"
#include "Application/WorldResource/PlayerHUDResource.h"

namespace App::Object
{
	using WorldResource::EHUDGaugeKind;
	using WorldResource::EHUDSubject;

	//======================================================================================
	// 開始
	//======================================================================================
	void BattleHUD::Start(Engine::GameObject::ObjectContext& a_context)
	{
		auto* _pObjectManager = a_context.pObjectManager;

		// 消したゲージを指したままの設定漏れを知らせる(未設定は問題にしない)
		Picker::CheckFound<UIGauge>(_pObjectManager, m_playerHealthGauge, "BattleHUD", "PlayerHealth");
		Picker::CheckFound<UIGauge>(_pObjectManager, m_boostGauge, "BattleHUD", "Boost");
		Picker::CheckFound<UIGauge>(_pObjectManager, m_chargeDashGauge, "BattleHUD", "ChargeDash");
		Picker::CheckFound<UIGauge>(_pObjectManager, m_rightWeaponHeatGauge, "BattleHUD", "RightWeaponHeat");
		Picker::CheckFound<UIGauge>(_pObjectManager, m_leftWeaponHeatGauge, "BattleHUD", "LeftWeaponHeat");
		Picker::CheckFound<UIGauge>(_pObjectManager, m_rightMissileGauge, "BattleHUD", "RightMissile");
		Picker::CheckFound<UIGauge>(_pObjectManager, m_leftMissileGauge, "BattleHUD", "LeftMissile");
		Picker::CheckFound<UIGauge>(_pObjectManager, m_altitudeGauge, "BattleHUD", "Altitude");
		Picker::CheckFound<UIGauge>(_pObjectManager, m_speedGauge, "BattleHUD", "Speed");
		Picker::CheckFound<UIGauge>(_pObjectManager, m_lockedEnemyHealthGauge, "BattleHUD", "LockedEnemyHealth");
	}

	//======================================================================================
	// 更新 : どのゲージに・どの値を・どう見せるか
	//--------------------------------------------------------------------------------------
	// 値は HUDGatherSystem が PlayerHUDResource へ集めてある(ECS の PostUpdate。ここより先に回る)。
	// 毎フレーム引き直すので、ロックが外れた・敵が消えた・武器を持ち替えた のいずれにも追従する
	//======================================================================================
	void BattleHUD::Update(Engine::GameObject::ObjectContext& a_context)
	{
		auto* _pWorld = a_context.pWorld;
		if (!_pWorld) return;
		if (!_pWorld->HasResource<WorldResource::PlayerHUDResource>()) return;

		const auto& _hud = _pWorld->GetResource<WorldResource::PlayerHUDResource>();

		// 機体
		ApplyGauge(a_context, m_playerHealthGauge, _hud.GetGauge(EHUDSubject::Player, EHUDGaugeKind::Health));
		ApplyGauge(a_context, m_boostGauge, _hud.GetGauge(EHUDSubject::Player, EHUDGaugeKind::BoostFuel));
		ApplyGauge(a_context, m_chargeDashGauge, _hud.GetGauge(EHUDSubject::Player, EHUDGaugeKind::ChargeDash));

		// 手の武器 : 熱は溜まるほど撃てなくなるので、残りで出す
		ApplyGauge(a_context, m_rightWeaponHeatGauge, _hud.GetGauge(EHUDSubject::RightWeapon, EHUDGaugeKind::Overheat), EGaugeDirection::Remaining);
		ApplyGauge(a_context, m_leftWeaponHeatGauge, _hud.GetGauge(EHUDSubject::LeftWeapon, EHUDGaugeKind::Overheat), EGaugeDirection::Remaining);

		// 肩の武器 : 満タンで撃てる
		ApplyGauge(a_context, m_rightMissileGauge, _hud.GetGauge(EHUDSubject::RightShoulderWeapon, EHUDGaugeKind::FireInterval));
		ApplyGauge(a_context, m_leftMissileGauge, _hud.GetGauge(EHUDSubject::LeftShoulderWeapon, EHUDGaugeKind::FireInterval));

		// 飛行 : 高度は ALTITUDE_DISPLAY_MAX で満タンとして見せる
		ApplyGauge(a_context, m_altitudeGauge, _hud.GetGauge(EHUDSubject::Player, EHUDGaugeKind::Altitude), EGaugeDirection::AsIs, ALTITUDE_DISPLAY_MAX);
		ApplyGauge(a_context, m_speedGauge, _hud.GetGauge(EHUDSubject::Player, EHUDGaugeKind::Speed));

		// 相手 : ロックしていない間は値なし(ゲージ側で隠れる)
		ApplyGauge(a_context, m_lockedEnemyHealthGauge, _hud.GetGauge(EHUDSubject::LockedEnemy, EHUDGaugeKind::Health));
	}

	//======================================================================================
	// ゲージ1本へ値を入れる
	//======================================================================================
	void BattleHUD::ApplyGauge(
		Engine::GameObject::ObjectContext& a_context,
		const Core::GUID& a_gaugeGUID,
		const WorldResource::HUDGaugeValue& a_value,
		EGaugeDirection a_direction,
		float a_displayMax)
	{
		UIGauge* _pGauge = Picker::Find<UIGauge>(a_context.pObjectManager, a_gaugeGUID);
		if (_pGauge == nullptr) return;

		// 相手が居ない・そのコンポーネントを持っていない
		if (!a_value.isValid)
		{
			_pGauge->ClearValue();
			return;
		}

		const float _max = (a_displayMax > 0.0f) ? a_displayMax : a_value.max;
		const float _current = (a_direction == EGaugeDirection::Remaining) ? (_max - a_value.current) : a_value.current;

		_pGauge->SetValue(_current, _max);
		_pGauge->SetLocked(a_value.isLocked);
	}

	//======================================================================================
	// アーカイブ
	//======================================================================================
	void BattleHUD::Archive(Engine::Persistence::Archive& a_ar, Engine::GameObject::ObjectContext& /*a_context*/)
	{
		// 後から足す値は区切りの末尾へ足すこと(古い .ob* の読み出しを崩さないため)
		Engine::Persistence::ArchiveSection _section(a_ar, "BattleHUD");

		a_ar.GUIDField("PlayerHealthGauge", m_playerHealthGauge);
		a_ar.GUIDField("BoostGauge", m_boostGauge);
		a_ar.GUIDField("ChargeDashGauge", m_chargeDashGauge);
		a_ar.GUIDField("RightWeaponHeatGauge", m_rightWeaponHeatGauge);
		a_ar.GUIDField("LeftWeaponHeatGauge", m_leftWeaponHeatGauge);
		a_ar.GUIDField("RightMissileGauge", m_rightMissileGauge);
		a_ar.GUIDField("LeftMissileGauge", m_leftMissileGauge);
		a_ar.GUIDField("AltitudeGauge", m_altitudeGauge);
		a_ar.GUIDField("SpeedGauge", m_speedGauge);
		a_ar.GUIDField("LockedEnemyHealthGauge", m_lockedEnemyHealthGauge);
	}

	//======================================================================================
	// インスペクター
	//======================================================================================
	void BattleHUD::DrawInspector(Engine::GameObject::ObjectContext& a_context)
	{
		auto* _pObjectManager = a_context.pObjectManager;

		Engine::EditorField::Header("BattleHUD");
		Engine::EditorField::HelpText("選んだ UIGauge へ毎フレーム値を入れる。ゲージの Source は Manual にしておく(そうでないとゲージ自身が値を上書きする)");

		Engine::EditorField::Header("Player");
		Picker::DrawCombo<UIGauge>("PlayerHealth", _pObjectManager, m_playerHealthGauge);
		Engine::EditorField::Tooltip("AP(プレイヤーの HP)");
		Picker::DrawCombo<UIGauge>("Boost", _pObjectManager, m_boostGauge);
		Engine::EditorField::Tooltip("ブーストの燃料");
		Picker::DrawCombo<UIGauge>("ChargeDash", _pObjectManager, m_chargeDashGauge);
		Engine::EditorField::Tooltip("チャージダッシュの溜まり具合");

		Engine::EditorField::Header("Hand Weapon");
		Picker::DrawCombo<UIGauge>("RightWeaponHeat", _pObjectManager, m_rightWeaponHeatGauge);
		Engine::EditorField::Tooltip("右手武器の熱。残り(最大 − 熱)で出す。オーバーヒート中は使えない状態になる");
		Picker::DrawCombo<UIGauge>("LeftWeaponHeat", _pObjectManager, m_leftWeaponHeatGauge);
		Engine::EditorField::Tooltip("左手武器の熱。残り(最大 − 熱)で出す。オーバーヒート中は使えない状態になる");

		Engine::EditorField::Header("Shoulder Weapon");
		Picker::DrawCombo<UIGauge>("RightMissile", _pObjectManager, m_rightMissileGauge);
		Engine::EditorField::Tooltip("右肩の武器が次を撃てるまでの溜まり具合(満タンで撃てる)");
		Picker::DrawCombo<UIGauge>("LeftMissile", _pObjectManager, m_leftMissileGauge);
		Engine::EditorField::Tooltip("左肩の武器が次を撃てるまでの溜まり具合(満タンで撃てる)");

		Engine::EditorField::Header("Flight");
		Picker::DrawCombo<UIGauge>("Altitude", _pObjectManager, m_altitudeGauge);
		Engine::EditorField::Tooltip("真下の地面までの高さ(m)。満タンは BattleHUD::ALTITUDE_DISPLAY_MAX");
		Picker::DrawCombo<UIGauge>("Speed", _pObjectManager, m_speedGauge);
		Engine::EditorField::Tooltip("速さ(km/h)");

		Engine::EditorField::Header("Target");
		Picker::DrawCombo<UIGauge>("LockedEnemyHealth", _pObjectManager, m_lockedEnemyHealthGauge);
		Engine::EditorField::Tooltip("ロック中の敵の HP。ロックしていない間は値なし");
	}
}
