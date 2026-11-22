#include "ShoulderWeaponItem.h"

#include "Application/Object/Sequence/Menu/GarageSequence/Attachment/AttachmentPoint/AttachmentItem/PrefabData.h"

#include "Engine/ECS/Schedule/SystemContext.h"	// ObjectContext が運ぶサービス群

#include "Application/Components/Weapon/Shoulder/MissileStateComponent.h"
#include "Application/Components/Weapon/Shoulder/MissileFireComponent.h"

namespace App::Object::Garage
{
	namespace
	{
		constexpr size_t RELOAD_ROW = 4;	// 再装填(次の一斉射までの時間)の項目
	}

	//======================================================================================
	// 項目名
	//======================================================================================
	const char* ShoulderWeaponItem::GetStatLabel(size_t a_row) const
	{
		static constexpr const char* LABELS[AttachmentStats::ROW_COUNT] = { "ATTACK", "MISSILES", "SALVO DAMAGE", "MISSILE SPEED", "RELOAD" };
		return (a_row < AttachmentStats::ROW_COUNT) ? LABELS[a_row] : "";
	}

	bool ShoulderWeaponItem::IsLowerBetterStat(size_t a_row) const
	{
		return a_row == RELOAD_ROW;
	}

	//======================================================================================
	// 種類 : 肩の武器は MissileStateComponent を持つ
	//======================================================================================
	bool ShoulderWeaponItem::IsMatchPrefab(Engine::ECS::World& a_world, const Engine::Resource::Prefab& a_prefab) const
	{
		return HasPrefabData<Component::MissileStateComponent>(a_world, a_prefab);
	}

	//======================================================================================
	// 性能 : 1発の攻撃力 / 一斉射の数 / 一斉射のダメージ / 弾速 / 次の一斉射までの時間
	//======================================================================================
	AttachmentStats ShoulderWeaponItem::BuildStats(Engine::GameObject::ObjectContext& a_context, const Engine::Resource::Prefab& a_prefab) const
	{
		AttachmentStats _stats = {};
		if (!a_context.pWorld) return _stats;

		auto& _world = *a_context.pWorld;
		const auto* _pState = FindPrefabData<Component::MissileStateComponent>(_world, a_prefab);
		const auto* _pFire = FindPrefabData<Component::MissileFireComponent>(_world, a_prefab);
		if (!_pState || !_pFire) return _stats;

		const float _attack = _pState->missileAttack;
		const float _count = static_cast<float>(_pFire->GetActiveBurstNum());
		const float _cycle = (_pFire->isBurst ? _pFire->burstTime * (std::max)(_count - 1.0f, 0.0f) : 0.0f) + _pFire->waitTime;

		_stats.mode = "HOMING MISSILE";
		_stats.valueArray = { _attack, _count, _attack * _count, _pState->missileSpeed, _cycle };
		_stats.textArray = {
			FormatStat("%.0f", _attack),
			FormatStat("%.0f", _count),
			FormatStat("%.0f", _attack * _count),
			FormatStat("%.0f MPS", _pState->missileSpeed),
			FormatStat("%.2f SEC", _cycle),
		};
		_stats.isValid = true;
		return _stats;
	}
}
