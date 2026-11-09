#include "WeaponMuzzleSystem.h"

#include "Engine/ECS/World/World.h"
#include "Engine/Resource/Manager/ResourceManager/ResourceManager.h"
#include "Engine/Resource/Data/Model/Model.h"

#include "Application/Components/Weapon/WeaponFireComponent.h"
#include "Application/Components/Weapon/WeaponConfig/MuzzleComponent.h"
#include "Application/Components/Weapon/WeaponConfig/WeaponAccuracyComponent.h"
#include "Application/Components/Weapon/Hand/WeaponStateComponent.h"
#include "Application/Components/Movement/ActualVelocityComponent.h"
#include "Application/Components/Transform/WorldMatrixComponent.h"
#include "Application/Components/Combat/AimResultComponent.h"
#include "Application/Components/Render/ModelComponent.h"
#include "Application/Components/Combat/TargetEntityComponent.h"
#include "Application/Components/Combat/AimPointComponent.h"
#include "Engine/ECS/Components/HierarchyComponent.h"

namespace App::System
{
	namespace WeaponMuzzle
	{
		Math::Vector3 GetMuzzleLocalPos(
			const Engine::Resource::ResourceManager& a_resourceManager,
			const Component::MuzzleComponent& a_muzzle,
			const Component::ModelComponent* a_pModel)
		{
			Math::Vector3 _localPos = { 0.0f, 0.0f, 0.0f };

			// ノードの番号は MuzzleStartSystem がハッシュから引いてある
			if (a_muzzle.isNodeValid && a_pModel)
			{
				if (const auto* _pModel = a_resourceManager.Get(a_pModel->handle))
				{
					const auto& _nodeVec = _pModel->GetOriginalNodeVec();
					if (a_muzzle.nodeIndex < _nodeVec.size())
					{
						const Math::Matrix& _nodeMat = _nodeVec[a_muzzle.nodeIndex].worldTransform;
						_localPos = { _nodeMat._41, _nodeMat._42, _nodeMat._43 };
					}
				}
			}

			return _localPos + a_muzzle.offset;
		}
	}

	namespace
	{
		//======================================================================================
		// 索敵で捉えている相手の狙ってほしい点を引く(敵が撃つとき)
		//
		// 敵は狙点(AimResultComponent)を持たないので、銃口の向きのまま撃つと
		// 機体の向き(左右だけ回る)で水平に飛び、上下にいる相手へ向かない。
		// 自分 → 親 と辿って TargetEntityComponent を探し、捉えている相手の
		// AimPointComponent の点(無ければ原点)と相手を返す。見失っている間は使わない。
		//======================================================================================
		bool FindTargetAimPos(Engine::ECS::World& a_world, Engine::ECS::Entity a_self, Math::Vector3& a_outPos, Engine::ECS::Entity& a_outEntity)
		{
			// 親を辿る深さの上限。親子が循環していても止まるように付けておく
			constexpr int MAX_DEPTH = 8;

			Engine::ECS::Entity _entity = a_self;
			for (int _d = 0; _d < MAX_DEPTH; ++_d)
			{
				if (_entity == Engine::ECS::Limits::INVALID_ENTITY) break;

				if (const auto* _pTarget = a_world.RefData<Component::TargetEntityComponent>(_entity))
				{
					const Engine::ECS::Entity _targetEntity = _pTarget->targetEntity;
					if (!_pTarget->isFind || _targetEntity == Engine::ECS::Limits::INVALID_ENTITY) return false;
					if (!a_world.HasComponent<Component::WorldMatrixComponent>(_targetEntity)) return false;

					const auto* _pTargetWorld = a_world.RefData<Component::WorldMatrixComponent>(_targetEntity);
					if (!_pTargetWorld) return false;

					a_outPos = Component::GetAimPointPos(a_world, _targetEntity, Math::Matrix(_pTargetWorld->worldMat));
					a_outEntity = _targetEntity;
					return true;
				}

				// 親へ
				const auto* _pHierarchy = a_world.RefData<Engine::ECS::HierarchyComponent>(_entity);
				if (!_pHierarchy) break;
				_entity = _pHierarchy->parentID;
			}

			return false;
		}

		//======================================================================================
		// 相手が今の速さで動いたとき、弾が届く頃にいる所
		//
		// 相手が止まっていれば今の位置のまま。a_leadRatio で手前に寄せる(1 で当たる所)
		//======================================================================================
		Math::Vector3 CalcLeadPos(
			Engine::ECS::World&  a_world,
			Engine::ECS::Entity  a_self,
			Engine::ECS::Entity  a_target,
			const Math::Vector3& a_targetPos,
			const Math::Vector3& a_spawnPos,
			float                a_leadRatio)
		{
			if (a_leadRatio <= 0.0f) return a_targetPos;

			const auto* _pState = a_world.RefData<Component::WeaponStateComponent>(a_self);
			if (!_pState || _pState->bulletSpeed <= 1e-3f) return a_targetPos;

			if (!a_world.HasComponent<Component::ActualVelocityComponent>(a_target)) return a_targetPos;
			const auto* _pVelocity = a_world.RefData<Component::ActualVelocityComponent>(a_target);
			if (!_pVelocity) return a_targetPos;

			const float _flightTime = (a_targetPos - a_spawnPos).Length() / _pState->bulletSpeed;
			return a_targetPos + Math::Vector3(_pVelocity->value) * (_flightTime * a_leadRatio);
		}

		//======================================================================================
		// 向きを円錐の中へ散らす(円錐の底の円に一様に落とす)
		//======================================================================================
		Math::Vector3 ApplySpread(const Math::Vector3& a_dir, float a_spreadDeg)
		{
			if (a_spreadDeg <= 0.0f) return a_dir;

			// 向きに垂直な2軸。真上を向いているときは別の軸から作る
			const Math::Vector3 _helper = (std::abs(a_dir.y) < 0.99f) ? Math::Vector3(0.0f, 1.0f, 0.0f) : Math::Vector3(1.0f, 0.0f, 0.0f);
			Math::Vector3 _right = _helper.Cross(a_dir);
			_right.Normalize();
			const Math::Vector3 _up = a_dir.Cross(_right);

			const float _radius = std::tan(DirectX::XMConvertToRadians(a_spreadDeg)) * std::sqrt(Math::Random::Float());
			const float _angle  = Math::Random::Float(0.0f, DirectX::XM_2PI);

			Math::Vector3 _result = a_dir + (_right * std::cos(_angle) + _up * std::sin(_angle)) * _radius;
			_result.Normalize();
			return _result;
		}

		/// <summary>
		/// このフレームに撃った武器の、弾を出す位置と向きを決める
		/// </summary>
		void RunWeaponMuzzle(
			Engine::ECS::Chunk* a_pChunk,
			uint32_t a_count,
			const Engine::ECS::SystemContext& a_ctx,
			std::span<Component::WeaponFireComponent> a_fireArray,
			std::span<const Component::MuzzleComponent> a_muzzleArray,
			std::span<const Component::WorldMatrixComponent> a_worldMatArray)
		{
			for (uint32_t _i = 0; _i < a_count; ++_i)
			{
				Component::WeaponFireComponent& _fire = a_fireArray[_i];
				if (!_fire.isFired) continue;

				const Component::MuzzleComponent& _muzzle = a_muzzleArray[_i];
				const Math::Matrix _m = a_worldMatArray[_i].worldMat;
				const Engine::ECS::Entity _self = a_pChunk->entityData[_i];

				//======================================================================
				// 基準の向き
				//----------------------------------------------------------------------
				// 狙点があるときは「狙いの向き(カメラ前方)」を基準にする。
				// 武器はアニメーションノードに追従していて、武器の軸が銃身の向きとは限らないため。
				// 無いときは銃口の向き(武器ローカルの dir)を使う。
				//
				// AimResultComponent は AimTargetSystem が計算し、
				// AttachmentDispatchSystem が親から配信してくる
				//======================================================================
				const Component::AimResultComponent* _pAim = a_ctx.pWorld->RefData<Component::AimResultComponent>(_self);

				// まだ一度も計算されていない(=原点が入っている)なら使わない
				if (_pAim && !_pAim->isValid) _pAim = nullptr;

				Math::Vector3 _baseDir = Math::Vector3::TransformNormal(_muzzle.dir, _m);
				const float _baseLenSq = _baseDir.LengthSquared();
				_baseDir = (_baseLenSq > 1e-8f) ? (_baseDir / std::sqrt(_baseLenSq)) : Math::Vector3(_m._31, _m._32, _m._33);

				if (_pAim)
				{
					const Math::Vector3 _aimDir = Math::Vector3(_pAim->dir);
					const float _aimDirLenSq = _aimDir.LengthSquared();
					if (_aimDirLenSq > 1e-8f) _baseDir = _aimDir / std::sqrt(_aimDirLenSq);
				}

				//======================================================================
				// 発射位置 : 銃口(ノード + offset)を武器のワールド行列でワールドへ
				//======================================================================
				const Math::Vector3 _muzzleLocalPos = WeaponMuzzle::GetMuzzleLocalPos(
					*a_ctx.pServices->pResourceManager, _muzzle, a_ctx.pWorld->RefData<Component::ModelComponent>(_self));
				const Math::Vector3 _spawnPos = Math::Vector3::Transform(_muzzleLocalPos, _m);

				//======================================================================
				// 射出方向 : 銃口から狙点へ向ける
				//======================================================================
				const auto* _pAccuracy = a_ctx.pWorld->RefData<Component::WeaponAccuracyComponent>(_self);

				Math::Vector3 _shootDir = _baseDir;
				if (_pAim)
				{
					Math::Vector3 _toTarget = Math::Vector3(_pAim->pos) - _spawnPos;

					// 狙点が銃口とほぼ同じ位置だと向きが定まらないので、その時は基準のまま
					if (_toTarget.LengthSquared() > 1e-6f)
					{
						_toTarget.Normalize();

						// 狙点が真後ろにある場合は採用しない。
						// (自機の手前の物を拾ってしまった時に、弾がカメラへ向かって
						//  飛んでいくのを防ぐための保険。基準は必ず狙いの向き)
						if (_toTarget.Dot(_baseDir) > 0.0f)
						{
							_shootDir = _toTarget;
						}
					}
				}
				else
				{
					// 狙点の無い撃ち手(敵)は、索敵で捉えている相手へ上下も含めて向ける
					Math::Vector3 _targetPos;
					Engine::ECS::Entity _targetEntity = Engine::ECS::Limits::INVALID_ENTITY;
					if (FindTargetAimPos(*a_ctx.pWorld, _self, _targetPos, _targetEntity))
					{
						const float _leadRatio = _pAccuracy ? _pAccuracy->leadRatio : 0.0f;
						_targetPos = CalcLeadPos(*a_ctx.pWorld, _self, _targetEntity, _targetPos, _spawnPos, _leadRatio);

						Math::Vector3 _toTarget = _targetPos - _spawnPos;
						if (_toTarget.LengthSquared() > 1e-6f)
						{
							_toTarget.Normalize();
							_shootDir = _toTarget;
						}
					}
				}

				if (_pAccuracy) _shootDir = ApplySpread(_shootDir, _pAccuracy->spreadDeg);

				_fire.spawnPos       = _spawnPos;
				_fire.shootDir       = _shootDir;
				_fire.muzzleLocalPos = _muzzleLocalPos;
			}
		}
	}

	void WeaponMuzzleSystem::Init(Engine::ECS::World& a_world)
	{
		a_world.ActiveTask<Component::WeaponFireComponent, const Component::MuzzleComponent, const Component::WorldMatrixComponent>(
			Engine::ECS::ESystemPhase::Update,
			"WeaponMuzzleSystem",
			RunWeaponMuzzle
		).OnWorker()
		// 順序 : 撃つと決まった武器(撃ち方のシステムが書く)だけを埋める
		.After({ "AutoFireSystem", "BurstFireSystem", "SemiAutoFireSystem" })
		// 絞り込みに使わない読み : 自分の狙点(AttachmentDispatchSystem が配る)とモデル
		.Reads<Component::AimResultComponent, Component::ModelComponent, Component::WeaponAccuracyComponent>()
		// 狙点の無い撃ち手 : 親を辿った索敵結果と、捉えている相手の位置・狙われる点
		.Reads<Component::TargetEntityComponent, Engine::ECS::HierarchyComponent, Component::AimPointComponent>()
		// 敵の先読み : 自分の弾の速さと相手の実速度
		.Reads<Component::WeaponStateComponent, Component::ActualVelocityComponent>();
	}
}
