#include "AnimatorInputSystem.h"

#include "Engine/ECS/World/World.h"

#include "Application/Components/Animation/AnimatorComponent.h"
#include "Application/Components/Animation/AnimatorInputComponent.h"
#include "Application/Components/Transform/LocalTransformComponent.h"
#include "Application/Components/Movement/LookAngleComponent.h"
#include "Application/Components/Combat/LockOnTargetComponent.h"
#include "Application/Components/Movement/DesiredVelocityComponent.h"
#include "Application/Components/Movement/ActualVelocityComponent.h"
#include "Application/Components/Physics/GroundStateComponent.h"
#include "Application/Components/Movement/ChargeDashComponent.h"
#include "Application/Components/Movement/BoostStateComponent.h"

namespace App::System
{
	namespace
	{
		namespace Anim = Engine::Graphics::Animation;
		using Slot = Component::EAnimatorInputSlot;

		/// <summary>
		/// 書く入力の名前と型(EAnimatorInputSlot と同じ並び)
		/// </summary>
		struct SlotDef
		{
			std::string_view name;
			Anim::EAnimatorInputType type;
		};
		constexpr std::array<SlotDef, static_cast<size_t>(Slot::Count)> SLOT_DEFS =
		{ {
			{ "BodyRotation",	Anim::EAnimatorInputType::Quaternion },
			{ "AimRotation",	Anim::EAnimatorInputType::Quaternion },
			{ "Velocity",		Anim::EAnimatorInputType::Vector3 },
			{ "MoveVelocity",	Anim::EAnimatorInputType::Vector3 },
			{ "IsAir",			Anim::EAnimatorInputType::Bool },
			{ "LeanLevel",		Anim::EAnimatorInputType::Float },
		} };

		// 前のめりの段階(アニメーターの leanLevelDegs の番号)
		constexpr float LEAN_LEVEL_NORMAL = 0.0f;
		constexpr float LEAN_LEVEL_BOOST = 1.0f;
		constexpr float LEAN_LEVEL_DASH = 2.0f;

		/// <summary>
		/// 書き込み先の枠の番号を、アニメーターの入力の定義から引き直す(構成が変わったときだけ)
		/// </summary>
		/// <param name="a_animator">アニメーター</param>
		/// <param name="a_rComp">入力。番号と、引いたときの版数を書く</param>
		void MapSlots(const Anim::Animator& a_animator, Component::AnimatorInputComponent& a_rComp)
		{
			if (a_rComp.mappedStructureVersion == a_animator.GetStructureVersion()) return;

			const auto& _inputs = a_animator.GetInputs();
			for (size_t _i = 0; _i < SLOT_DEFS.size(); ++_i)
			{
				// 同じ名前・同じ型の入力だけに書く(型が違えば書かない)
				uint32_t _index = a_animator.FindInputIndex(Core::String::ToHash(SLOT_DEFS[_i].name));
				if (_index != Anim::ANIMATOR_INVALID_INDEX && _inputs[_index].type != SLOT_DEFS[_i].type) _index = Anim::ANIMATOR_INVALID_INDEX;
				a_rComp.slotIndices[_i] = _index;
			}

			// 構成が変わると枠の並びも変わるので、前の値は捨てる
			a_rComp.input = {};
			a_rComp.mappedStructureVersion = a_animator.GetStructureVersion();
		}

		/// <summary>
		/// 狙う向きを作る : 視点角。ロック中は「自分 → ロック相手」の向き
		/// </summary>
		/// <remarks>視点角には自分の位置が入っていないので、ロック中は自機が画面の中央から外れるほどずれるため</remarks>
		/// <param name="a_pLook">視点角(無ければ正面)</param>
		/// <param name="a_pLockOn">ロック(無ければ視点角)</param>
		/// <param name="a_bodyPosition">機体のワールドの位置</param>
		/// <returns>狙う向き(ワールド)</returns>
		Math::Quaternion CalcAimRotation(const Component::LookAngleComponent* a_pLook, const Component::LockOnTargetComponent* a_pLockOn, const Math::Vector3& a_bodyPosition)
		{
			float _aimYaw = a_pLook ? DirectX::XMConvertToRadians(a_pLook->Yaw) : 0.0f;
			float _aimPitch = a_pLook ? DirectX::XMConvertToRadians(-a_pLook->Pitch) : 0.0f;
			if (a_pLockOn && a_pLockOn->IsLocked())
			{
				Math::Vector3 _toTarget = Math::Vector3(a_pLockOn->lockedPos) - a_bodyPosition;
				const float _lenSq = _toTarget.LengthSquared();
				if (_lenSq > 1e-6f)
				{
					_toTarget /= std::sqrt(_lenSq);
					_aimYaw = std::atan2(_toTarget.x, _toTarget.z);
					_aimPitch = std::asin(std::clamp(-_toTarget.y, -1.0f, 1.0f));
				}
			}
			return Math::Quaternion::CreateFromYawPitchRoll(_aimYaw, _aimPitch, 0.0f);
		}

		/// <summary>
		/// 1体ぶんの入力を書く(持っているコンポーネントだけ引く)
		/// </summary>
		/// <param name="a_ctx">システムの文脈</param>
		/// <param name="a_entity">エンティティ</param>
		/// <param name="a_trs">機体の位置と向き</param>
		/// <param name="a_rComp">書き込み先</param>
		void WriteInput(const Engine::ECS::SystemContext& a_ctx, const Engine::ECS::Entity& a_entity, const Component::LocalTransformComponent& a_trs, Component::AnimatorInputComponent& a_rComp)
		{
			auto& _world = *a_ctx.pWorld;
			auto& _input = a_rComp.input;
			auto _Index = [&a_rComp](Slot a_slot) { return a_rComp.slotIndices[static_cast<size_t>(a_slot)]; };

			const Math::Vector3 _bodyPosition(a_trs.pos);
			_input.SetQuaternion(_Index(Slot::BodyRotation), Math::Quaternion(a_trs.quat));

			_input.SetQuaternion(_Index(Slot::AimRotation), CalcAimRotation(
				_world.RefData<Component::LookAngleComponent>(a_entity),
				_world.RefData<Component::LockOnTargetComponent>(a_entity),
				_bodyPosition));

			// 速度 : 加減速を持つ機体は実速度、持たなければ目標速度
			Math::Vector3 _desiredVelocity = {};
			if (const auto* _pDesired = _world.RefData<Component::DesiredVelocityComponent>(a_entity)) _desiredVelocity = Math::Vector3(_pDesired->value);
			const auto* _pActual = _world.RefData<Component::ActualVelocityComponent>(a_entity);
			_input.SetVector3(_Index(Slot::Velocity), _pActual ? Math::Vector3(_pActual->value) : _desiredVelocity);
			_input.SetVector3(_Index(Slot::MoveVelocity), _desiredVelocity);

			// 空中 : 接地していない間と、チャージダッシュ中(地面すれすれでも体ごと倒したい)。接地判定を持たないものは地上
			const auto* _pDash = _world.RefData<Component::ChargeDashComponent>(a_entity);
			const bool _isChargeDashing = _pDash && _pDash->isDashing;
			const auto* _pGround = _world.RefData<Component::GroundStateComponent>(a_entity);
			_input.SetBool(_Index(Slot::IsAir), _isChargeDashing || (_pGround && !_pGround->isGround));

			// 前のめりの段階 : チャージダッシュ > ブースト(押し続けている間と、踏み込みの初動が残っている間) > 通常
			const auto* _pBoost = _world.RefData<Component::BoostStateComponent>(a_entity);
			const bool _isBoost = _pBoost && (_pBoost->isBoosting || (_pBoost->tapBoostTimer > 0.0f));
			_input.SetFloat(_Index(Slot::LeanLevel), _isChargeDashing ? LEAN_LEVEL_DASH : (_isBoost ? LEAN_LEVEL_BOOST : LEAN_LEVEL_NORMAL));
		}
	}

	void AnimatorInputSystem::Init(Engine::ECS::World& a_world)
	{
		// 自分のチャンクの入力だけを書く(ほかのコンポーネントは読むだけ)ので、ワーカーで回す
		a_world.ActiveTask<const Component::AnimatorComponent, const Component::LocalTransformComponent, Component::AnimatorInputComponent>(
			Engine::ECS::ESystemPhase::Animation,
			"AnimatorInputSystem",
			[](
				Engine::ECS::Chunk* a_pChunk,
				uint32_t a_count,
				const Engine::ECS::SystemContext& a_ctx,
				const Component::AnimatorComponent* a_animatorArray,
				const Component::LocalTransformComponent* a_trsArray,
				Component::AnimatorInputComponent* a_inputArray
			)
			{
				for (uint32_t _i = 0; _i < a_count; ++_i)
				{
					// 使うアニメーター(作り直しの後)の入力の定義に合わせて書く
					const Anim::Animator* _pAnimator = a_animatorArray[_i].pAnimator;
					if (!_pAnimator) continue;

					MapSlots(*_pAnimator, a_inputArray[_i]);
					WriteInput(a_ctx, a_pChunk->entityData[_i], a_trsArray[_i], a_inputArray[_i]);
				}
			}
		).OnWorker()
		// 絞り込みに使わない読み : 持っているときだけ引く
		.Reads<Component::LookAngleComponent, Component::LockOnTargetComponent, Component::DesiredVelocityComponent,
			Component::ActualVelocityComponent, Component::GroundStateComponent, Component::ChargeDashComponent, Component::BoostStateComponent>()
		// アニメーターの差し替え(pAnimator)が済んでから、その定義の並びで書く
		.After("AnimatorSystem_Rebuild")
		.Before("AnimatorSystem");
	}
}
