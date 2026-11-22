#include "HandWeaponItem.h"

#include "Application/Object/Sequence/Menu/GarageSequence/Attachment/AttachmentPoint/AttachmentItem/PrefabData.h"

#include "Engine/ECS/Schedule/SystemContext.h"	// ObjectContext が運ぶサービス群
#include "Engine/Resource/Manager/ResourceManager/ResourceManager.h"

#include "Application/Components/Weapon/Hand/WeaponStateComponent.h"
#include "Application/Components/Weapon/WeaponConfig/AutoFireComponent.h"
#include "Application/Components/Weapon/WeaponConfig/BurstFireComponent.h"
#include "Application/Components/Weapon/WeaponConfig/SemiAutoFireComponent.h"
#include "Application/Components/Weapon/WeaponConfig/WeaponOverHeatComponent.h"
#include "Application/Components/Weapon/WeaponConfig/WeaponReloadComponent.h"
#include "Application/Components/Weapon/Projectile/ProjectileComponent.h"

namespace App::Object::Garage
{
	//======================================================================================
	// 項目名
	//======================================================================================
	const char* HandWeaponItem::GetStatLabel(size_t a_row) const
	{
		static constexpr const char* LABELS[AttachmentStats::ROW_COUNT] = { "ATTACK", "FIRE RATE", "DPS", "BULLET SPEED", "SUSTAIN" };
		return (a_row < AttachmentStats::ROW_COUNT) ? LABELS[a_row] : "";
	}

	//======================================================================================
	// 種類 : 手の武器は WeaponStateComponent を持つ
	//======================================================================================
	bool HandWeaponItem::IsMatchPrefab(Engine::ECS::World& a_world, const Engine::Resource::Prefab& a_prefab) const
	{
		return HasPrefabData<Component::WeaponStateComponent>(a_world, a_prefab);
	}

	//======================================================================================
	// 性能 : 攻撃力 / 毎秒の発射数 / 毎秒のダメージ / 弾速 / 熱(弾倉)が尽きるまでの発射数
	//======================================================================================
	AttachmentStats HandWeaponItem::BuildStats(Engine::GameObject::ObjectContext& a_context, const Engine::Resource::Prefab& a_prefab) const
	{
		AttachmentStats _stats = {};
		if (!a_context.pWorld || !a_context.pServices || !a_context.pServices->pResourceManager) return _stats;

		auto& _world = *a_context.pWorld;
		auto& _rm = *a_context.pServices->pResourceManager;

		const auto* _pState = FindPrefabData<Component::WeaponStateComponent>(_world, a_prefab);
		if (!_pState) return _stats;

		// 攻撃力 : 0 以下なら弾のプレハブの値(WeaponProjectileSpawnSystem と同じ)
		float _attack = _pState->bulletAttack;
		if (!(_attack > 0.0f) && _pState->bulletPrefabGUID.IsValid())
		{
			const auto _bulletRef = _rm.LoadImmediate<Engine::Resource::Prefab>(_pState->bulletPrefabGUID);
			if (const auto* _pBullet = _rm.Get(_bulletRef))
			{
				if (const auto* _pProjectile = FindPrefabData<Component::ProjectileComponent>(_world, *_pBullet))
				{
					_attack = _pProjectile->damage;
				}
			}
		}

		// 毎秒の発射数と撃ち方
		float _rate = 0.0f;
		if (const auto* _pAuto = FindPrefabData<Component::AutoFireComponent>(_world, a_prefab))
		{
			_rate = _pAuto->fireRate;
			_stats.mode = "FULL AUTO";
		}
		else if (const auto* _pBurst = FindPrefabData<Component::BurstFireComponent>(_world, a_prefab))
		{
			// 1バースト = 間隔 (発数 - 1) 回 + 撃ち切ってからの待ち
			const float _num = static_cast<float>(_pBurst->burstNum);
			const float _cycle = _pBurst->burstTime * (std::max)(_num - 1.0f, 0.0f) + _pBurst->waitTime;
			_rate = (_cycle > 0.0f) ? _num / _cycle : 0.0f;
			_stats.mode = std::to_string(_pBurst->burstNum) + "-ROUND BURST";
		}
		else if (const auto* _pSemi = FindPrefabData<Component::SemiAutoFireComponent>(_world, a_prefab))
		{
			_rate = (_pSemi->waitTime > 0.0f) ? 1.0f / _pSemi->waitTime : 0.0f;
			_stats.mode = "SEMI AUTO";
		}

		// 熱(弾倉)が尽きるまでの発射数。どちらも無ければ上限なし
		float _sustain = STAT_NO_LIMIT;
		std::string _sustainText = "NO LIMIT";
		if (const auto* _pHeat = FindPrefabData<Component::WeaponOverHeatComponent>(_world, a_prefab))
		{
			if (_pHeat->perShot > 0.0f)
			{
				_sustain = std::ceil(_pHeat->limit / _pHeat->perShot);
				_sustainText = FormatStat("%.0f RDS", _sustain);
			}
		}
		else if (const auto* _pReload = FindPrefabData<Component::WeaponReloadComponent>(_world, a_prefab))
		{
			_sustain = static_cast<float>(_pReload->magazineMaxCapacity);
			_sustainText = FormatStat("%.0f RDS", _sustain);
		}

		_stats.valueArray = { _attack, _rate, _attack * _rate, _pState->bulletSpeed, _sustain };
		_stats.textArray = {
			FormatStat("%.0f", _attack),
			FormatStat("%.1f RPS", _rate),
			FormatStat("%.0f", _attack * _rate),
			FormatStat("%.0f MPS", _pState->bulletSpeed),
			_sustainText,
		};
		_stats.isValid = true;
		return _stats;
	}
}
