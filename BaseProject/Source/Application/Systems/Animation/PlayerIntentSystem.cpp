#include "PlayerIntentSystem.h"
#include "Engine/Graphics/Animation/AnimatorInstance/AnimatorInstance.h"
#include "Engine/ECS/World/World.h"
#include "Application/Components/Movement/MoveIntentComponent.h"
#include "Application/Components/Combat/ActionIntentComponent.h"
#include "Application/Components/Animation/AnimatorComponent.h"
#include "Application/Components/Movement/BoostParamsComponent.h"
#include "Application/Components/Movement/BoostStateComponent.h"
#include "Application/Components/Movement/ChargeDashComponent.h"
#include "Application/Components/Physics/GroundStateComponent.h"


namespace App::System
{
	//==========================================================================================
	// PlayerIntentSystem
	//
	// 入力・状態から、アニメーターのインスタンスのパラメータを毎フレーム更新する。
	//
	// パラメータは全レイヤーで共有なので、インスタンスへ1回書けば上半身のレイヤーにも効く。
	// 実行中に設計図の定義は足さない(ワーカーと設計図を取り合わないため)。
	// 遷移に使うパラメータは、設計図の定義に入れておくこと
	//
	// AnimatorComponent はハンドルを読むだけなので const。
	// 値を書き込むのはハンドルの先のインスタンス(プール)で、コンポーネント自体は触らない
	//==========================================================================================
	namespace
	{
		/// <summary>
		/// プレイヤーの入力から、アニメーターのパラメータを書く
		/// </summary>
		void RunPlayerIntent(
			Engine::ECS::Chunk* a_pChunk,
			uint32_t a_count,
			const Engine::ECS::SystemContext& a_ctx,
			std::span<const Component::MoveIntentComponent> a_moveIntentArray,
			std::span<const Component::BoostParamsComponent> /*a_boostComp*/,
			std::span<const Component::AnimatorComponent> a_animatorArray)
		{
			// 毎フレーム計算するのは無駄なので、パラメータ名のハッシュ値はstaticで保持しておく
			static const UINT SPEED_HASH = Core::String::ToHash("Speed");
			static const UINT JUMP_HASH = Core::String::ToHash("Jump");
			static const UINT IS_GROUND_HASH = Core::String::ToHash("IsGround");
			static const UINT IS_SHOOT_HASH = Core::String::ToHash("IsShoot");
			static const UINT IS_BOOST_HASH = Core::String::ToHash("IsBoost");
			static const UINT IS_CHARGE_BOOST_HASH = Core::String::ToHash("IsChargeBoost");

			auto& _instancePool = a_ctx.pWorld->RefResource<Engine::Pool::ItemPool<Engine::Graphics::Animation::AnimatorInstance>>();

			for (size_t _i = 0; _i < a_count; ++_i)
			{
				const Component::MoveIntentComponent& _intentComp = a_moveIntentArray[_i];
				const Component::AnimatorComponent& _animComp = a_animatorArray[_i];
				const Engine::ECS::Entity _self = a_pChunk->entityData[_i];

				// 入力・状態から値を集める
				// 移動量から「Speed」: XとZの入力値からベクトルの長さ（速さ）を求める
				const float _speed = std::sqrt((_intentComp.value.x * _intentComp.value.x) +
					(_intentComp.value.z * _intentComp.value.z));

				// ジャンプ入力(Y軸にジャンプ入力が入っている場合は true)
				const bool _isJump = _intentComp.value.y > 0.0f;

				//--------------------------------------------------------------------------
				// 地面に接しているかの判定
				//
				// 接地判定(GroundStateComponent)は足元のレイを持つものにしか付かないので、
				// アーキタイプを狭めないようにエンティティ単位で参照する。
				// 持っていなければ接地していない扱い(以前の StateMachineComponent::isGround の既定値と同じ)
				//--------------------------------------------------------------------------
				bool _isGround = false;
				if (a_ctx.pWorld->HasComponent<Component::GroundStateComponent>(_self))
				{
					if (const auto* _pGround = a_ctx.pWorld->RefData<Component::GroundStateComponent>(_self))
					{
						_isGround = _pGround->isGround;
					}
				}

				//--------------------------------------------------------------------------
				// 銃関係(発射中)
				//
				// ActionIntentComponent は付いていないキャラもいるので、
				// アーキタイプを狭めないようにエンティティ単位で参照する。
				// 左右どちらかを撃っていれば「撃っている」とする。
				//--------------------------------------------------------------------------
				const Component::ActionIntentComponent* _pActionIntent = nullptr;
				if (a_ctx.pWorld->HasComponent<Component::ActionIntentComponent>(_self))
				{
					_pActionIntent = a_ctx.pWorld->RefData<Component::ActionIntentComponent>(_self);
				}

				//--------------------------------------------------------------------------
				// ブースト中か(押し続けている間と、踏み込みの初動が残っている間。チャージダッシュ中も含める)
				//
				// 状態(BoostStateComponent)は BoostParamsComponent の必須コンポーネントなので
				// 必ず付いているが、絞り込みの配列には入れていないのでエンティティ単位で引く
				//--------------------------------------------------------------------------
				bool _isBoost = false;
				bool _isChargeBoost = false;
				if (const auto* _pBoostState = a_ctx.pWorld->RefData<Component::BoostStateComponent>(_self))
				{
					_isBoost = _pBoostState->isBoosting || (_pBoostState->tapBoostTimer > 0.0f);
				}
				if (a_ctx.pWorld->HasComponent<Component::ChargeDashComponent>(_self))
				{
					if (const auto* _pDash = a_ctx.pWorld->RefData<Component::ChargeDashComponent>(_self))
					{
						_isBoost |= _pDash->isDashing;
						_isChargeBoost = _pDash->isDashing;
					}
				}

				// インスタンスへ書く(パラメーターは全レイヤーで共有なので1回でよい)。
				// 定義に無い名前は書いても遷移には使われない(実行中に定義は足さない)
				auto* _pInstance = _instancePool.Ref(_animComp.instanceHandle);
				if (!_pInstance) continue;

				Engine::Graphics::Animation::ParamSet& _rParam = _pInstance->RefParam();
				_rParam.SetFloat(SPEED_HASH, _speed);
				_rParam.SetBool(JUMP_HASH, _isJump);
				_rParam.SetBool(IS_GROUND_HASH, _isGround);
				_rParam.SetBool(IS_BOOST_HASH, _isBoost);
				_rParam.SetBool(IS_CHARGE_BOOST_HASH, _isChargeBoost);
				if (_pActionIntent)
				{
					_rParam.SetBool(IS_SHOOT_HASH, _pActionIntent->IsAnyWeaponShoot());
				}
			}
		}
	}

	void PlayerIntentSystem::Init(Engine::ECS::World& a_world)
	{
		a_world.ActiveTask<const Component::MoveIntentComponent, const Component::BoostParamsComponent, const Component::AnimatorComponent>(
			Engine::ECS::ESystemPhase::PreUpdate,
			"PlayerIntentSystem",
			RunPlayerIntent
		)
		// 絞り込みに使わない読み : 持っているときだけ RefData で読む。
		// 宣言しないと ActionIntent を書くジョブ(EnemyShootIntentSystem)と同時に走りうる
		.Reads<Component::ActionIntentComponent, Component::GroundStateComponent, Component::BoostStateComponent, Component::ChargeDashComponent>()
		// パラメーターをアニメーターのインスタンスへ書く
		.WritesResource<Engine::Pool::ItemPool<Engine::Graphics::Animation::AnimatorInstance>>();
	}
}
