#include "MissileSoundSystem.h"

#include "Application/ECS/World/APPWorld.h"
#include "Engine/Audio/AudioManager.h"

#include "Application/Components/Audio/MissileLockSoundComponent.h"
#include "Application/Components/Audio/MissileLaunchSoundComponent.h"
#include "Application/Components/Weapon/Shoulder/MissileFireComponent.h"

namespace App::System
{
	//==========================================================================================
	// MissileSoundSystem
	//
	// ミサイルのロック音と発射音を鳴らす。どちらもロックや発射の処理には触らず、
	// 数の増え方(MissileLockComponent::lockCount / MissileFireComponent の fireCount)だけを見る。
	//
	// ・単発の音は鳴らしたらすぐ手放す(ReleaseSoundInstanceOnFinish)。
	//   次の音が前の音を切らず、借りたものを持ち続けなくて済む。
	// ・サウンドを鳴らすのでメインのタスクで回す。ロックと発射が進む帯の後ろの PostUpdate に置く。
	//   差で見ているので、前後しても1フレーム遅れるだけで数え漏れない。
	//==========================================================================================
	namespace
	{
		// 同じフレームに何発も出たとき(全弾同時の武器など)に重ねる上限
		constexpr int MAX_LAUNCH_PER_FRAME = 3;

		void PlayOneShot(Engine::Audio::AudioManager& a_audio, const Core::GUID& a_guid, float a_volume)
		{
			if (a_guid == Core::DEFAULT_GUID) return;

			const auto _handle = a_audio.CreateSoundInstance(a_guid, false);
			auto* _pInstance = a_audio.RefInstance(_handle);
			if (!_pInstance) return;

			_pInstance->SetVolume(a_volume);
			_pInstance->Play(false);
			a_audio.ReleaseSoundInstanceOnFinish(_handle);
		}
	}

	void MissileSoundSystem::Init(App::ECS::APPWorld& a_world)
	{
		//--------------------------------------------------------------------------
		// ロック音 : 増えたぶんを数えて、間を置いて順に鳴らす
		//--------------------------------------------------------------------------
		a_world.ActiveTask<const Component::MissileLockComponent, Component::MissileLockSoundComponent>(
			Engine::ECS::ESystemType::PostUpdate,
			"MissileLockSoundSystem",
			[]
			(
				Engine::ECS::Chunk* /*a_pChunk*/,
				uint32_t a_count,
				const Engine::ECS::SystemContext& a_ctx,
				Component::ActiveTag* /*a_tags*/,
				const Component::MissileLockComponent* a_lockArray,
				Component::MissileLockSoundComponent* a_soundArray
			)
			{
				if (!a_ctx.pServices || !a_ctx.pServices->pAudioManager) return;
				auto& _audio = *a_ctx.pServices->pAudioManager;

				for (size_t _i = 0; _i < a_count; ++_i)
				{
					const Component::MissileLockComponent& _lock = a_lockArray[_i];
					Component::MissileLockSoundComponent&  _sound = a_soundArray[_i];

					for (int _s = 0; _s < Component::MissileLockComponent::SIDE_COUNT; ++_s)
					{
						const int _lockCount = _lock.sides[_s].lockCount;
						_sound.pending += (std::max)(_lockCount - _sound.lastLockCount[_s], 0);
						_sound.lastLockCount[_s] = _lockCount;
					}
					_sound.pending = (std::min)(_sound.pending, _sound.maxPending);

					// 撃った・やめたら残りは鳴らさない
					if (!_lock.IsAnyCharging()) _sound.pending = 0;

					_sound.timer -= a_ctx.dt;
					if (_sound.pending <= 0 || _sound.timer > 0.0f) continue;

					PlayOneShot(_audio, _sound.soundGUID, _sound.volume);
					--_sound.pending;
					_sound.timer = _sound.interval;
				}
			}
		);

		//--------------------------------------------------------------------------
		// 発射音 : 撃った数が増えたぶんだけ鳴らす
		//--------------------------------------------------------------------------
		a_world.ActiveTask<const Component::MissileFireComponent, Component::MissileLaunchSoundComponent>(
			Engine::ECS::ESystemType::PostUpdate,
			"MissileLaunchSoundSystem",
			[]
			(
				Engine::ECS::Chunk* /*a_pChunk*/,
				uint32_t a_count,
				const Engine::ECS::SystemContext& a_ctx,
				Component::ActiveTag* /*a_tags*/,
				const Component::MissileFireComponent* a_fireArray,
				Component::MissileLaunchSoundComponent* a_soundArray
			)
			{
				if (!a_ctx.pServices || !a_ctx.pServices->pAudioManager) return;
				auto& _audio = *a_ctx.pServices->pAudioManager;

				for (size_t _i = 0; _i < a_count; ++_i)
				{
					Component::MissileLaunchSoundComponent& _sound = a_soundArray[_i];
					const int _fireCount = a_fireArray[_i].runtimeData.fireCount;

					// 減っていたら次の一斉射が始まっている
					if (_fireCount < _sound.lastFireCount) _sound.lastFireCount = 0;

					const int _fired = (std::min)(_fireCount - _sound.lastFireCount, MAX_LAUNCH_PER_FRAME);
					_sound.lastFireCount = _fireCount;

					for (int _n = 0; _n < _fired; ++_n)
					{
						PlayOneShot(_audio, _sound.soundGUID, _sound.volume);
					}
				}
			}
		);
	}
}
