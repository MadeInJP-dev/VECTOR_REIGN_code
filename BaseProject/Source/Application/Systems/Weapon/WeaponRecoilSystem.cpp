#include "WeaponRecoilSystem.h"

#include "Application/ECS/World/APPWorld.h"

#include "Application/Components/Weapon/WeaponFireComponent.h"
#include "Application/Components/Weapon/WeaponConfig/WeaponRecoilComponent.h"
#include "Application/Components/Input/PlayerControllTag.h"
#include "Application/Components/Transform/HierarchyComponent.h"
#include "Application/Components/Physics/Collider.h"

#include "Application/InstanceResource/CameraShakeResource.h"

#include "ProjectileSpawn.h"

namespace App::System
{
	//==========================================================================================
	// WeaponRecoilSystem
	//
	// 撃った手持ちの武器(WeaponFireComponent::isFired)の反動を、CameraShakeResource へ足す。
	//
	// ・効くのはプレイヤー(PlayerControllTag を持つ本体)の武器だけ。
	//   武器は本体の子なので、弾の発射元と同じく親を辿って本体を引く(ResolveShooterEntity)。
	// ・弾が出なかったフレームは WeaponProjectileSpawnSystem が isFired を下ろすので、その後に読む。
	// ・共有のリソースへ足すのでメインスレッドで回す。
	//==========================================================================================
	void WeaponRecoilSystem::Init(App::ECS::APPWorld& a_world)
	{
		a_world.ActiveTask<const Component::WeaponFireComponent, const Component::WeaponRecoilComponent>(
			Engine::ECS::ESystemType::Update,
			"WeaponRecoilSystem",
			[]
			(
				Engine::ECS::Chunk* a_pChunk,
				uint32_t a_count,
				const Engine::ECS::SystemContext& a_ctx,
				Component::ActiveTag*,
				const Component::WeaponFireComponent* a_fireArray,
				const Component::WeaponRecoilComponent* a_recoilArray
			)
			{
				for (uint32_t _i = 0; _i < a_count; ++_i)
				{
					if (!a_fireArray[_i].isFired) continue;

					const Engine::ECS::Entity _owner = ProjectileSpawn::ResolveShooterEntity(*a_ctx.pWorld, a_pChunk->entityData[_i]);
					if (!a_ctx.pWorld->HasComponent<Component::PlayerControllTag>(_owner)) continue;

					const Component::WeaponRecoilComponent& _recoil = a_recoilArray[_i];
					auto& _shake = a_ctx.pWorld->RefResource<InstanceResource::CameraShakeResource>();
					_shake.AddTrauma(_recoil.shake);
					_shake.AddKick(_recoil.kick);
				}
			}
		)
		// 順序 : 弾が出なかった印(isFired を下ろす)が付いた後に読む
		.After("WeaponProjectileSpawnSystem")
		// 絞り込みに使わない読み : 親を辿った本体(ResolveShooterEntity)とプレイヤーの印
		.Reads<Component::HierarchyComponent, Component::ColliderComponent, Component::PlayerControllTag>()
		.WritesResource<InstanceResource::CameraShakeResource>();
	}
}
