#include "CameraShakeSystem.h"

#include "Engine/ECS/World/World.h"

#include "Application/WorldResource/CameraShakeResource.h"
#include "Application/WorldResource/UserDataResource.h"
#include "Application/Game/UserData/UserData.h"

namespace App::System
{
	//==========================================================================================
	// CameraShakeSystem
	//
	// CameraShakeResource の trauma(揺れの元)と kick(跳ね上げ)から、
	// メインカメラのローカルに掛ける行列(shakeMat)を作る。
	//
	//   揺れ     = 周波数の違う3本の正弦波の和(-1〜1)× trauma。向き(縦・横・ひねり)と位置で別の組
	//   跳ね上げ = kick 度だけ上を向く。撃つたびに足され、kickReturn の速さで戻る
	//
	// ・trauma は traumaDecay で線形に減らす。連射中は撃つたびに足されるので揺れ続ける。
	// ・どちらにもユーザー設定の「画面の揺れ(%)」を掛ける。0% なら一切揺らさない。
	// ・揺れていない間は時計を 0 に戻すので、毎回同じ揺れ方から始まる。
	//==========================================================================================
	namespace
	{
		// 跳ね上げ(度)がこれより小さくなったら 0 にそろえる
		constexpr float MIN_KICK = 0.001f;

		//--------------------------------------------------------------------------------------
		// 周波数の違う3本の正弦波の和(-1〜1)。a_seed で組をずらす
		//--------------------------------------------------------------------------------------
		float ShakeNoise(float a_time, float a_frequency, float a_seed)
		{
			const float _w = DirectX::XM_2PI * a_frequency * a_time;
			return
				std::sin(_w + a_seed)                 * 0.5f +
				std::sin(_w * 1.73f + a_seed * 2.3f)  * 0.3f +
				std::sin(_w * 2.91f + a_seed * 4.1f)  * 0.2f;
		}

		// ユーザー設定の「画面の揺れ」(0〜1)。設定が引けないワールドでは 100%
		float GetUserShakeScale(Engine::ECS::World* a_pWorld)
		{
			const WorldResource::UserDataResource* _pUserData = WorldResource::UserDataResource::Find(a_pWorld);
			if (!_pUserData || !_pUserData->pUserData) return 1.0f;

			return static_cast<float>(_pUserData->pUserData->GetGraphicsSettings().screenShake) / 100.0f;
		}
	}

	void CameraShakeSystem::Init(Engine::ECS::World& a_world)
	{
		a_world.CustomTask(
			Engine::ECS::ESystemPhase::Camera,
			"CameraShakeSystem",
			Engine::ECS::ReadList<>{},
			Engine::ECS::WriteList<>{},
			[](const Engine::ECS::SystemContext& a_ctx)
			{
				if (!a_ctx.pWorld) return;

				auto& _shake = a_ctx.pWorld->RefResource<WorldResource::CameraShakeResource>();

				// ---- 減らす ----
				_shake.trauma = (std::max)(_shake.trauma - _shake.traumaDecay * a_ctx.dt, 0.0f);
				_shake.kick *= std::exp(-_shake.kickReturn * a_ctx.dt);
				if (_shake.kick < MIN_KICK) _shake.kick = 0.0f;

				const float _userScale = std::clamp(GetUserShakeScale(a_ctx.pWorld), 0.0f, 2.0f);
				if ((_shake.trauma <= 0.0f && _shake.kick <= 0.0f) || _userScale <= 0.0f)
				{
					_shake.time = 0.0f;
					_shake.shakeMat = Math::Matrix::Identity();
					return;
				}

				_shake.time += a_ctx.dt;

				// ---- 揺れ ----
				const float _angle = DirectX::XMConvertToRadians(_shake.maxAngle) * _shake.trauma * _userScale;
				const float _offset = _shake.maxOffset * _shake.trauma * _userScale;

				const float _pitch = ShakeNoise(_shake.time, _shake.frequency, 0.0f) * _angle;
				const float _yaw   = ShakeNoise(_shake.time, _shake.frequency, 1.7f) * _angle;
				const float _roll  = ShakeNoise(_shake.time, _shake.frequency, 3.1f) * _angle * 0.5f;

				const Math::Vector3 _pos = Math::Vector3(
					ShakeNoise(_shake.time, _shake.frequency, 5.3f),
					ShakeNoise(_shake.time, _shake.frequency, 7.9f),
					0.0f) * _offset;

				// ---- 跳ね上げ ----
				// X 軸まわりの正の回転は前方が下を向くので、上を向かせるには負にする
				const float _kick = DirectX::XMConvertToRadians(_shake.kick) * _userScale;

				_shake.shakeMat =
					Math::Matrix::CreateFromYawPitchRoll(_yaw, _pitch - _kick, _roll) *
					Math::Matrix::CreateTranslation(_pos);
			}
		)
		.ReadsResource<WorldResource::UserDataResource>()
		.WritesResource<WorldResource::CameraShakeResource>();
	}
}
