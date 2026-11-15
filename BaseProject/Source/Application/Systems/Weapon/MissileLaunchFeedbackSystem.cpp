#include "MissileLaunchFeedbackSystem.h"

#include "Engine/ECS/World/World.h"
#include "Engine/ECS/Components/HierarchyComponent.h"
#include "Engine/Resource/Manager/ResourceManager/ResourceManager.h"
#include "Engine/Effect/EffectPlayer.h"
#include "Engine/Graphics/Particle/GPU/EmitterSlotPool/EmitterSlotPool.h"

#include "Application/Components/Weapon/Shoulder/MissileFireComponent.h"
#include "Application/Components/Weapon/WeaponConfig/MuzzleComponent.h"
#include "Application/Components/Transform/WorldMatrixComponent.h"
#include "Application/Components/Effect/EffectAssetComponent.h"
#include "Application/Components/Effect/EffectRuntimeComponent.h"
#include "Application/Components/Effect/EffectPlayRequestComponent.h"
#include "Application/Components/Effect/EffectOverrideComponent.h"
#include "Application/Components/Physics/ColliderComponent.h"
#include "Application/Components/Input/PlayerControlTag.h"
#include "Application/WorldResource/CameraShakeResource.h"

#include "Application/Utility/ProjectileSpawn.h"

namespace App::System
{
	void MissileLaunchFeedbackSystem::Init(Engine::ECS::World& a_world)
	{
		a_world.ActiveTask<const Component::MissileFireComponent, const Component::MuzzleComponent, const Component::WorldMatrixComponent,
			const Component::EffectAssetComponent, Component::EffectRuntimeComponent, Component::EffectPlayRequestComponent, Component::EffectOverrideComponent>(
			Engine::ECS::ESystemPhase::PostUpdate,
			"MissileLaunchFeedbackSystem",
			[]
			(
				Engine::ECS::Chunk* a_pChunk,
				uint32_t a_count,
				const Engine::ECS::SystemContext& a_ctx,
				const Component::MissileFireComponent* a_fireArray,
				const Component::MuzzleComponent* a_muzzleArray,
				const Component::WorldMatrixComponent* a_worldMatArray,
				const Component::EffectAssetComponent*,
				Component::EffectRuntimeComponent* a_runtimeArray,
				Component::EffectPlayRequestComponent* a_requestArray,
				Component::EffectOverrideComponent* a_overrideArray
			)
			{
				for (uint32_t _i = 0; _i < a_count; ++_i)
				{
					const Component::MissileFireComponent& _fire = a_fireArray[_i];
					const auto& _rt = _fire.runtimeData;
					if (_rt.firedThisFrame <= 0) continue;

					//------------------------------------------------------------------
					// カメラの揺れ : プレイヤーが撃ったときだけ。同じフレームに何発か出たらそのぶん足す
					//------------------------------------------------------------------
					const Engine::ECS::Entity _owner = Utility::ProjectileSpawn::ResolveShooterEntity(*a_ctx.pWorld, a_pChunk->entityData[_i]);
					if (_fire.launchShake > 0.0f && a_ctx.pWorld->HasComponent<Component::PlayerControlTag>(_owner))
					{
						auto& _shake = a_ctx.pWorld->RefResource<WorldResource::CameraShakeResource>();
						_shake.AddTrauma(_fire.launchShake * static_cast<float>(_rt.firedThisFrame));
					}

					//------------------------------------------------------------------
					// 発射炎 : 最後に撃った1発の位置と向きで、武器の再生枠を頭から出し直す
					//------------------------------------------------------------------
					const Component::MuzzleComponent& _muzzle = a_muzzleArray[_i];
					if (_muzzle.muzzleEffect.guid == Core::DEFAULT_GUID) continue;

					Component::EffectRuntimeComponent& _runtime = a_runtimeArray[_i];
					auto* _pEffect = a_ctx.pServices->pResourceManager->Ref(_runtime.effectHandle);
					if (!_pEffect) continue;

					// 位置と向きは「武器の行列から拡縮を落とした座標系」で渡す(MuzzleFlashSystem と同じ理由)
					const Math::Matrix _weaponRTInvMat =
						Engine::Graphics::Particle::EmitterSlotPool::StripScale(Math::Matrix(a_worldMatArray[_i].worldMat)).Invert();

					Component::EffectOverrideComponent& _override = a_overrideArray[_i];
					_override.effectScale = _muzzle.muzzleEffect.scale;
					_override.isOverrideTransform = true;
					_override.overridePosOffset = Math::Vector3::Transform(_rt.lastLaunchPos, _weaponRTInvMat);
					_override.overrideEmitDir = Math::Vector3::TransformNormal(_rt.lastShootDir, _weaponRTInvMat);

					// isPlay は立てたまま(下ろすと止まる)。頭出しは Play を直接呼ぶ
					a_requestArray[_i].isPlay = true;
					Engine::Effect::EffectPlayer::Play(*_pEffect, _runtime.instance);
				}
			}
		)
		// 順序 : 撃った数と位置が書かれた後に読む
		.After("MissileFireSystem")
		// 絞り込みに使わない読み : 親を辿った本体(ResolveShooterEntity)とプレイヤーの印
		.Reads<Engine::ECS::HierarchyComponent, Component::ColliderComponent, Component::PlayerControlTag>()
		.WritesResource<WorldResource::CameraShakeResource>();
	}
}
