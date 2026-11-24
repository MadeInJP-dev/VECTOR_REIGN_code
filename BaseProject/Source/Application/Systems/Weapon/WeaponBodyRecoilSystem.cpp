#include "WeaponBodyRecoilSystem.h"

#include "Engine/ECS/World/World.h"
#include "Engine/ECS/Components/HierarchyComponent.h"
#include "Engine/Graphics/Animation/AnimatorInstance/AnimatorInstance.h"

#include "Application/Components/Animation/AnimatorComponent.h"
#include "Application/Components/Attachment/WeaponMountComponent.h"
#include "Application/Components/Weapon/WeaponFireComponent.h"
#include "Application/Components/Weapon/Shoulder/MissileFireComponent.h"
#include "Application/Components/Weapon/WeaponConfig/BodyRecoilComponent.h"

namespace App::System
{
	//==========================================================================================
	// WeaponBodyRecoilSystem
	//
	// 撃った武器の取り付け口(手・肩の左右)に合わせて、持っている機体のアニメーターの
	// 反動のレイヤーを頭から再生させる(トリガー Recoil<口> を立て、強さ Recoil<口>Weight を書く)。
	//
	// ・揺れ方はアニメーターの単発・加算のレイヤーが決める。連射でも頭から再生し直すので振れ幅は増えない。
	// ・武器は取り付け口の子、取り付け口は機体の子なので、親を辿って口の種類と機体を引く。
	// ・アニメーターに反動のトリガーが無い機体(敵など)では何もしない(値の箱へ要素を足さないため)。
	// ・手の武器は撃ったフレーム(WeaponFireComponent::isFired)に、同じフレームのポーズへ間に合う Update で引く。
	//   肩の武器は撃つのが PostUpdate(MissileFireSystem)なので、撃った数の増え方を見て次のフレームのポーズで揺らす。
	// ・インスタンスの値の箱を書くのでメインスレッドで回し、WritesResource で宣言する。
	//==========================================================================================
	namespace
	{
		namespace Anim = Engine::Graphics::Animation;
		using InstancePool = Engine::Pool::ItemPool<Anim::AnimatorInstance>;

		// 親を辿る深さの上限(親子が循環していても止まるように)
		constexpr int MAX_DEPTH = 8;

		/// <summary>取り付け口ごとのトリガーと強さのパラメーター(EWeaponMount と同じ並び)</summary>
		struct RecoilParam
		{
			UINT triggerHash;
			UINT weightHash;
		};
		constexpr RecoilParam RECOIL_PARAMS[] =
		{
			{ Core::String::ToHash("RecoilHandR"),		Core::String::ToHash("RecoilHandRWeight") },
			{ Core::String::ToHash("RecoilHandL"),		Core::String::ToHash("RecoilHandLWeight") },
			{ Core::String::ToHash("RecoilShoulderR"),	Core::String::ToHash("RecoilShoulderRWeight") },
			{ Core::String::ToHash("RecoilShoulderL"),	Core::String::ToHash("RecoilShoulderLWeight") },
		};

		/// <summary>
		/// 武器から親を辿り、取り付け口の種類と、アニメーターを持つ機体を引く
		/// </summary>
		/// <param name="a_world">ワールド</param>
		/// <param name="a_weapon">武器のエンティティ</param>
		/// <param name="a_outMount">取り付け口の種類</param>
		/// <param name="a_outBody">機体</param>
		/// <returns>どちらも見つかったら true</returns>
		bool ResolveMountAndBody(Engine::ECS::World& a_world, Engine::ECS::Entity a_weapon, Component::EWeaponMount& a_outMount, Engine::ECS::Entity& a_outBody)
		{
			bool _hasMount = false;
			Engine::ECS::Entity _entity = a_weapon;
			for (int _d = 0; _d < MAX_DEPTH && _entity != Engine::ECS::Limits::INVALID_ENTITY; ++_d)
			{
				if (!_hasMount)
				{
					if (const auto* _pMount = a_world.RefData<Component::WeaponMountComponent>(_entity))
					{
						a_outMount = _pMount->mount;
						_hasMount = true;
					}
				}
				else if (a_world.HasComponent<Component::AnimatorComponent>(_entity))
				{
					a_outBody = _entity;
					return true;
				}

				const auto* _pHierarchy = a_world.RefData<Engine::ECS::HierarchyComponent>(_entity);
				if (!_pHierarchy) break;
				_entity = _pHierarchy->parentID;
			}
			return false;
		}

		/// <summary>
		/// 撃った武器の反動のレイヤーを、機体のアニメーターで頭から再生させる
		/// </summary>
		/// <param name="a_world">ワールド</param>
		/// <param name="a_weapon">撃った武器</param>
		/// <param name="a_strength">強さ(レイヤーの効き)</param>
		void PullRecoil(Engine::ECS::World& a_world, Engine::ECS::Entity a_weapon, float a_strength)
		{
			if (!(a_strength > 0.0f)) return;

			Component::EWeaponMount _mount = Component::EWeaponMount::RightHand;
			Engine::ECS::Entity _body = Engine::ECS::Limits::INVALID_ENTITY;
			if (!ResolveMountAndBody(a_world, a_weapon, _mount, _body)) return;

			const size_t _mountIndex = static_cast<size_t>(_mount);
			if (_mountIndex >= std::size(RECOIL_PARAMS)) return;
			const RecoilParam& _param = RECOIL_PARAMS[_mountIndex];

			const auto* _pAnimComp = a_world.RefData<Component::AnimatorComponent>(_body);
			if (!_pAnimComp || !_pAnimComp->pAnimator) return;
			const auto& _params = _pAnimComp->pAnimator->GetParams();
			if (Anim::FindParamIndex(_params, _param.triggerHash) == Anim::ANIMATOR_INVALID_INDEX) return;

			auto* _pInstance = a_world.RefResource<InstancePool>().Ref(_pAnimComp->instanceHandle);
			if (!_pInstance) return;

			_pInstance->RefParam().SetTrigger(_param.triggerHash);
			if (Anim::FindParamIndex(_params, _param.weightHash) != Anim::ANIMATOR_INVALID_INDEX)
			{
				_pInstance->RefParam().SetFloat(_param.weightHash, a_strength);
			}
		}
	}

	void WeaponBodyRecoilSystem::Init(Engine::ECS::World& a_world)
	{
		//--------------------------------------------------------------------------------------
		// 手の武器 : 撃ったフレームに引く
		//--------------------------------------------------------------------------------------
		a_world.ActiveTask<const Component::WeaponFireComponent>(
			Engine::ECS::ESystemPhase::Update,
			"WeaponBodyRecoilSystem",
			[](
				Engine::ECS::Chunk* a_pChunk,
				uint32_t a_count,
				const Engine::ECS::SystemContext& a_ctx,
				const Component::WeaponFireComponent* a_fireArray
			)
			{
				for (uint32_t _i = 0; _i < a_count; ++_i)
				{
					if (!a_fireArray[_i].isFired) continue;

					const Engine::ECS::Entity _weapon = a_pChunk->entityData[_i];
					const auto* _pRecoil = a_ctx.pWorld->RefData<Component::BodyRecoilComponent>(_weapon);
					PullRecoil(*a_ctx.pWorld, _weapon, _pRecoil ? _pRecoil->strength : 1.0f);
				}
			}
		)
		// 順序 : 弾が出なかった印(isFired を下ろす)が付いた後に読む
		.After("WeaponProjectileSpawnSystem")
		// 絞り込みに使わない読み : 強さ・親を辿った取り付け口と機体のアニメーター
		.Reads<Component::BodyRecoilComponent, Engine::ECS::HierarchyComponent, Component::WeaponMountComponent, Component::AnimatorComponent>()
		.WritesResource<InstancePool>();

		//--------------------------------------------------------------------------------------
		// 肩の武器 : 撃った数が増えたら引く(一斉射の1発ごと)
		//--------------------------------------------------------------------------------------
		a_world.ActiveTask<const Component::MissileFireComponent, Component::BodyRecoilComponent>(
			Engine::ECS::ESystemPhase::PostUpdate,
			"WeaponBodyRecoilSystem_Missile",
			[](
				Engine::ECS::Chunk* a_pChunk,
				uint32_t a_count,
				const Engine::ECS::SystemContext& a_ctx,
				const Component::MissileFireComponent* a_fireArray,
				Component::BodyRecoilComponent* a_recoilArray
			)
			{
				for (uint32_t _i = 0; _i < a_count; ++_i)
				{
					Component::BodyRecoilComponent& _recoil = a_recoilArray[_i];
					const int _fireCount = a_fireArray[_i].runtimeData.fireCount;

					// 減っていたら次の一斉射が始まっている
					if (_fireCount < _recoil.lastMissileFireCount) _recoil.lastMissileFireCount = 0;
					const bool _isFired = (_fireCount > _recoil.lastMissileFireCount);
					_recoil.lastMissileFireCount = _fireCount;

					if (_isFired) PullRecoil(*a_ctx.pWorld, a_pChunk->entityData[_i], _recoil.strength);
				}
			}
		)
		// 順序 : 撃った数が進んだ後に読む
		.After("MissileFireSystem")
		// 順序 : ノードに付いて行くもの(FollowAnimationNodeSystem)の後。
		//   あちらはインスタンスのポーズを読み、こちらは同じプールの値の箱(次のフレームのトリガー)を書くので
		//   読み書きだけだと「反動 → 付いて行く → 行列 → 一斉射 → 発射 → 反動」と循環する。
		//   中身は重ならないので、付いて行く方を先に決める
		.After("FollowAnimationNodeSystem")
		// 絞り込みに使わない読み : 親を辿った取り付け口と機体のアニメーター
		.Reads<Engine::ECS::HierarchyComponent, Component::WeaponMountComponent, Component::AnimatorComponent>()
		.WritesResource<InstancePool>();
	}
}
