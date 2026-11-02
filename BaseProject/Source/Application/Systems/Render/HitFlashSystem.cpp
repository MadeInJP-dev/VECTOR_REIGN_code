#include "HitFlashSystem.h"

#include "Application/ECS/World/APPWorld.h"

#include "Application/Components/Combat/HealthComponent.h"
#include "Application/Components/Render/HitFlashComponent.h"
#include "Application/Components/Render/ModelComponent.h"
#include "Application/Components/Input/PlayerControllTag.h"

namespace App::System
{
	//==========================================================================================
	// HitFlashSystem
	//
	// 体力が前のフレームより減ったら光り具合(weight)を 1 に立て、duration 秒で 0 へ落とす。
	// 光は ModelComponent::flashEmissive(実行中の値)へ書き、描画で発光に足される。
	//
	// ・体力の差で見るので、弾・爆風・体当たりのどれで減っても光る。
	// ・落とし方は (1 - t)^2。出だしを強く、尾を短くして「パッ」と見せる。
	// ・プレイヤーは光らせない(被弾は DamageEffectPass で見せている)。
	// ・自分のチャンクの値だけを書くのでワーカーで回す。
	//==========================================================================================
	void HitFlashSystem::Init(App::ECS::APPWorld& a_world)
	{
		a_world.ActiveJobTask<Component::HitFlashComponent, const Component::HealthComponent, Component::ModelComponent>(
			Engine::ECS::ESystemType::PostUpdate,
			"HitFlashSystem",
			[](
				Engine::ECS::Chunk* a_pChunk,
				uint32_t a_count,
				const Engine::ECS::SystemContext& a_ctx,
				Component::ActiveTag* /*a_tags*/,
				Component::HitFlashComponent* a_flashArray,
				const Component::HealthComponent* a_healthArray,
				Component::ModelComponent* a_modelArray
			)
			{
				for (uint32_t _i = 0; _i < a_count; ++_i)
				{
					Component::HitFlashComponent& _flash = a_flashArray[_i];
					const Component::HealthComponent& _health = a_healthArray[_i];
					Component::ModelComponent& _model = a_modelArray[_i];

					// ---- 被弾を見る ----
					const bool _isHit = (_flash.prevHealth >= 0.0f && _health.currentHealth < _flash.prevHealth);
					_flash.prevHealth = _health.currentHealth;

					if (_isHit && !a_ctx.pWorld->HasComponent<Component::PlayerControllTag>(a_pChunk->entityData[_i]))
					{
						_flash.weight = 1.0f;
					}

					// ---- 消していく ----
					if (_flash.weight <= 0.0f)
					{
						_model.flashEmissive = { 0.0f, 0.0f, 0.0f };
						continue;
					}

					const float _strength = _flash.weight * _flash.weight * _flash.intensity;
					_model.flashEmissive = _flash.color * _strength;

					_flash.weight = (std::max)(_flash.weight - a_ctx.dt / (std::max)(_flash.duration, 1e-3f), 0.0f);
				}
			}
		)
		// 順序 : 体力を減らした後に差を見る
		.After({ "HealthSystem" })
		// 絞り込みに使わない読み : プレイヤーかどうか
		.Reads<Component::PlayerControllTag>();
	}
}
