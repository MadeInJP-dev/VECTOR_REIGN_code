#include "HPScaleEffectSystem.h"

#include "Engine/ECS/World/World.h"
#include "Engine/Resource/Manager/ResourceManager/ResourceManager.h"

#include "Application/Components/Character/HPScaleEffectComponent.h"
#include "Application/Components/Combat/HealthComponent.h"
#include "Application/Components/Render/ModelComponent.h"
#include "Application/Components/Animation/AnimatorComponent.h"
#include "Engine/ECS/Components/HierarchyComponent.h"
#include "Application/Components/Transform/WorldMatrixComponent.h"
#include "Application/Components/Effect/EffectPlayRequestComponent.h"
#include "Application/Utility/EffectSpawnHelper.h"

namespace App::System
{
	namespace
	{
		//--------------------------------------------------------------------------
		// 体力の割合からダメージレベルを決める
		//--------------------------------------------------------------------------
		Component::EDamageLevel CalcDamageLevel(const Component::HealthComponent& a_health)
		{
			if (a_health.maxHealth <= 0.0f) return Component::EDamageLevel::Normal;

			for (const auto _level : { Component::EDamageLevel::Severe, Component::EDamageLevel::Critical, Component::EDamageLevel::Damaged })
			{
				// 割り算すると丁度 30% が誤差で超えてしまうので、掛け算で比べる
				if (a_health.currentHealth * 100.0f <= a_health.maxHealth * static_cast<float>(_level)) return _level;
			}
			return Component::EDamageLevel::Normal;
		}

		//--------------------------------------------------------------------------
		// ダメージレベルの設定を引く。Normal は何も出さないので nullptr
		//--------------------------------------------------------------------------
		const Component::HPScaleEffectLevelParam* FindLevelParam(const Component::HPScaleEffectComponent& a_comp)
		{
			switch (a_comp.damageLevel)
			{
			case Component::EDamageLevel::Damaged:	return &a_comp.damagedParam;
			case Component::EDamageLevel::Critical:	return &a_comp.criticalParam;
			case Component::EDamageLevel::Severe:	return &a_comp.severeParam;
			default:								return nullptr;
			}
		}

		//--------------------------------------------------------------------------
		// ランダムな向き(長さ 1)
		//--------------------------------------------------------------------------
		Math::Vector3 RandomDir()
		{
			Math::Vector3 _dir(
				Math::Random::Float(-1.0f, 1.0f),
				Math::Random::Float(-1.0f, 1.0f),
				Math::Random::Float(-1.0f, 1.0f));

			if (_dir.LengthSquared() < 1e-6f) return Math::Vector3(0.0f, 1.0f, 0.0f);

			_dir.Normalize();
			return _dir;
		}

		//--------------------------------------------------------------------------
		// エフェクトを出す箇所の数を合わせる
		//
		// 減らすときは後ろから外し、増やすときはまだ使っていない候補から選ぶ。
		// 今出している場所が別の場所へ飛ばないよう、残せるものは残す
		//--------------------------------------------------------------------------
		void AdjustPoints(Component::HPScaleEffectComponent& a_comp, const std::vector<int>& a_nodes, int a_wantCount)
		{
			const int _count = std::clamp(a_wantCount, 0, Component::MAX_HP_SCALE_EFFECT_POINTS);
			a_comp.pointCount = (std::min)(a_comp.pointCount, _count);

			std::vector<int> _candidates;
			for (const int _node : a_nodes)
			{
				const auto _begin = a_comp.points.begin();
				const auto _end = _begin + a_comp.pointCount;
				const bool _isUsed = std::any_of(_begin, _end, [&](const Component::HPScaleEffectPoint& a_point) { return a_point.nodeIdx == _node; });
				if (!_isUsed) _candidates.push_back(_node);
			}

			while (a_comp.pointCount < _count && !_candidates.empty())
			{
				const int _pick = Math::Random::Int(0, static_cast<int>(_candidates.size()) - 1);

				Component::HPScaleEffectPoint& _point = a_comp.points[a_comp.pointCount];
				_point.nodeIdx = _candidates[_pick];
				_point.offsetDir = RandomDir();
				_point.hasSmokeTrail = false;
				++a_comp.pointCount;

				_candidates[_pick] = _candidates.back();
				_candidates.pop_back();
			}
		}

		//--------------------------------------------------------------------------
		// 次に出すまでの時間を入れ直す
		//
		// 箇所ごとに 0 〜 間隔 のどこかから始める。そろえて始めると全部の箇所が同時に弾けてしまう
		//--------------------------------------------------------------------------
		void ResetTimers(Component::HPScaleEffectComponent& a_comp, const Component::HPScaleEffectLevelParam& a_param)
		{
			for (int _i = 0; _i < a_comp.pointCount; ++_i)
			{
				Component::HPScaleEffectPoint& _point = a_comp.points[_i];
				_point.sparkTimer = Math::Random::Float(0.0f, a_param.sparkInterval);
				_point.electricityTimer = Math::Random::Float(0.0f, a_param.electricityInterval);
				_point.smokeTimer = Math::Random::Float(0.0f, a_param.smokeInterval);
			}
		}

		//--------------------------------------------------------------------------
		// 時間を進める。出す番が来たら true を返して次の間隔を入れる
		//--------------------------------------------------------------------------
		bool TickTimer(float& a_timer, float a_interval, float a_jitter, float a_dt)
		{
			if (a_interval <= 0.0f) return false;

			a_timer -= a_dt;
			if (a_timer > 0.0f) return false;

			a_timer = Math::Random::Deviation(a_interval, a_interval * a_jitter);
			return true;
		}

		/// <summary>
		/// 番が来た箇所からエフェクトを出す
		/// </summary>
		void SpawnPointEffects(
			Engine::ECS::World& a_world,
			Engine::ECS::Entity a_self,
			const Component::HPScaleEffectLevelParam* a_pParam,
			std::span<const Engine::Resource::NodePoseMatrix> a_nodePoseVec,
			const Math::Vector3& a_ownerScale,
			float a_dt,
			Component::HPScaleEffectComponent& a_effect)
		{
			//------------------------------------------------------
			// 箇所ごとに、番が来たものを出す
			//------------------------------------------------------
			for (int _p = 0; _p < a_effect.pointCount; ++_p)
			{
				Component::HPScaleEffectPoint& _point = a_effect.points[_p];

				const bool _isSpark = TickTimer(_point.sparkTimer, a_pParam->sparkInterval, a_effect.intervalJitter, a_dt);
				const bool _isElectricity = TickTimer(_point.electricityTimer, a_pParam->electricityInterval, a_effect.intervalJitter, a_dt);
				const bool _isSmoke = TickTimer(_point.smokeTimer, a_pParam->smokeInterval, a_effect.intervalJitter, a_dt);
				const bool _isSmokeTrail = !_point.hasSmokeTrail && _p < a_pParam->smokePointCount;
				if (!_isSpark && !_isElectricity && !_isSmoke && !_isSmokeTrail) continue;

				if (_point.nodeIdx < 0 || _point.nodeIdx >= static_cast<int>(a_nodePoseVec.size())) continue;

				const Math::Vector3 _localPos =
					a_nodePoseVec[_point.nodeIdx].world.Translation() * a_ownerScale +
					_point.offsetDir * a_effect.pointOffset;

				// 火花は箇所の外側へ向けて弾けさせる。雷と煙はアセットの向きのまま
				if (_isSpark)
				{
					App::Utility::ReserveSpawnAttachedEffect(a_world, a_effect.sparkGUID, a_self, _localPos, _point.offsetDir, a_effect.effectScale);
				}
				if (_isElectricity)
				{
					App::Utility::ReserveSpawnAttachedEffect(a_world, a_effect.electricityGUID, a_self, _localPos, {}, a_effect.effectScale);
				}
				if (_isSmoke && _p < a_pParam->smokePointCount)
				{
					App::Utility::ReserveSpawnAttachedEffect(a_world, a_effect.smokeGUID, a_self, _localPos, {}, a_effect.effectScale);
				}
				if (_isSmokeTrail)
				{
					_point.hasSmokeTrail = true;
					App::Utility::ReserveSpawnAttachedEffect(
						a_world, a_effect.smokeTrailGUID, a_self, _localPos, {}, a_effect.effectScale,
						{ a_world.GetCompTypeID<Component::HPScaleSmokeTrailTag>() });
				}
			}
		}

		/// <summary>
		/// エフェクトを読み切って先読みし、進み具合を戻す
		/// </summary>
		void RunHPScaleFixup(
			Engine::ECS::Chunk* /*a_pChunk*/,
			uint32_t a_count,
			const Engine::ECS::SystemContext& a_ctx,
			std::span<Component::HPScaleEffectComponent> a_effectArray)
		{
			auto* _pResourceManager = a_ctx.pServices->pResourceManager;
			if (!_pResourceManager) return;

			const auto _acquire = [&](Engine::Handle<Engine::Resource::EffectAsset>& a_handle, const Core::GUID& a_guid)
			{
				if (a_guid == Core::DEFAULT_GUID)
				{
					a_handle = {};
					return;
				}
				_pResourceManager->LoadImmediate(a_handle, a_guid);
				App::Utility::WarmupEffectParticles(*a_ctx.pServices, a_handle);
			};

			for (size_t _i = 0; _i < a_count; ++_i)
			{
				Component::HPScaleEffectComponent& _effect = a_effectArray[_i];
				_effect.damageLevel = Component::EDamageLevel::Normal;
				_effect.pointCount = 0;

				_acquire(_effect.smokeHandle, _effect.smokeGUID);
				_acquire(_effect.smokeTrailHandle, _effect.smokeTrailGUID);
				_acquire(_effect.sparkHandle, _effect.sparkGUID);
				_acquire(_effect.electricityHandle, _effect.electricityGUID);
			}
		}

		/// <summary>
		/// 体力を見て、番が来た箇所からエフェクトを出す
		/// </summary>
		void RunHPScaleEffect(
			Engine::ECS::Chunk* a_pChunk,
			uint32_t a_count,
			const Engine::ECS::SystemContext& a_ctx,
			std::span<Component::HPScaleEffectComponent> a_effectArray,
			std::span<const Component::HealthComponent> a_healthArray,
			std::span<const Component::ModelComponent> a_modelArray,
			std::span<const Component::AnimatorComponent> a_animatorArray,
			std::span<const Component::WorldMatrixComponent> a_worldMatArray)
		{
			auto& _world = *a_ctx.pWorld;

			for (size_t _i = 0; _i < a_count; ++_i)
			{
				Component::HPScaleEffectComponent& _effect = a_effectArray[_i];
				const Component::HealthComponent& _health = a_healthArray[_i];
				const Engine::ECS::Entity _self = a_pChunk->entityData[_i];

				// 死んだら止める
				if (_health.isDead)
				{
					_effect.pointCount = 0;
					continue;
				}

				// モデルに候補が無ければ出せない(読み込み中もここで弾かれる)
				const auto* _pModel = a_ctx.pServices->pResourceManager->Get(a_modelArray[_i].handle);
				if (!_pModel || !_pModel->GetOptionData()) continue;

				//------------------------------------------------------
				// ダメージレベルが変わったら、箇所を選び直す
				//------------------------------------------------------
				const Component::EDamageLevel _level = CalcDamageLevel(_health);
				if (_level != _effect.damageLevel)
				{
					_effect.damageLevel = _level;

					const auto* _pNewParam = FindLevelParam(_effect);
					AdjustPoints(_effect, _pModel->GetOptionData()->effectMeshNodeIndices, _pNewParam ? _pNewParam->pointCount : 0);
					if (_pNewParam) ResetTimers(_effect, *_pNewParam);
				}

				const auto* _pParam = FindLevelParam(_effect);
				if (!_pParam || _effect.pointCount <= 0) continue;

				const auto _nodePoseVec = Component::GetAnimatorNodePose(_world, a_animatorArray[_i]);
				if (_nodePoseVec.empty()) continue;

				// 付けたエフェクトは親の拡縮を継がないので、ノードの位置には機体のスケールを掛けて渡す
				Math::Vector3 _ownerScale;
				Math::Quaternion _ownerRot;
				Math::Vector3 _ownerPos;
				Math::Matrix _ownerMat(a_worldMatArray[_i].worldMat);
				if (!_ownerMat.Decompose(_ownerScale, _ownerRot, _ownerPos))
				{
					_ownerScale = Math::Vector3(1.0f, 1.0f, 1.0f);
				}

				SpawnPointEffects(_world, _self, _pParam, _nodePoseVec, _ownerScale, a_ctx.dt, _effect);
			}
		}

		/// <summary>
		/// 親が死んだ・居なくなったら、煙の軌道を止めて消す
		/// </summary>
		void RunSmokeTrailCleanup(
			Engine::ECS::Chunk* a_pChunk,
			uint32_t a_count,
			const Engine::ECS::SystemContext& a_ctx,
			std::span<const Component::HPScaleSmokeTrailTag> /*a_tagArray*/,
			std::span<const Engine::ECS::HierarchyComponent> a_hierarchyArray,
			std::span<Component::EffectPlayRequestComponent> a_requestArray)
		{
			auto& _world = *a_ctx.pWorld;

			for (size_t _i = 0; _i < a_count; ++_i)
			{
				const Engine::ECS::Entity _parent = a_hierarchyArray[_i].parentID;

				const bool _isParentAlive =
					_parent != Engine::ECS::Limits::INVALID_ENTITY &&
					_world.IsAliveEntity(_parent) &&
					!Component::IsDeadEntity(_world, _parent);
				if (_isParentAlive) continue;

				a_requestArray[_i].isPlay = false;
				_world.ReserveReleaseEntity(a_pChunk->entityData[_i]);
			}
		}
	}

	//==========================================================================================
	// HPScaleEffectSystem
	//
	// 体力の割合からダメージレベルを決め、レベルごとの数だけモデルのノードを選んで
	// そこからエフェクトを出す。
	//
	// ・エフェクトは機体に付けたまま出す(ReserveSpawnAttachedEffect)。
	//   チャージダッシュは 90m/秒 出るので、その場に置くと機体だけ先へ行ってしまう。
	//   煙の粒はワールド空間なので、機体が動けば後ろへたなびく。
	// ・出す位置はそのフレームのノードの位置に固定する(ノードには追従しない)。
	//   どれも短いエフェクトなので、動きのずれは目立たない。
	// ・止まっているときの黒煙は Damage_Smoke(立ち上る柱)。アセット側の MaxEmitSpeed で動くと止まる。
	//   動いているときは Damage_SmokeTrail(動いた距離で粒を出すのでミサイルのように線で残る)。
	//   軌道は箇所に1つずつ付けっぱなしにする。何度も出し直すと、重なった所だけ濃くなって縞になるため。
	// ・死んだら止める。死亡の演出は DeathMotionComponent の仕事。
	//==========================================================================================
	void HPScaleEffectSystem::Init(Engine::ECS::World& a_world)
	{
		//--------------------------------------------------------------------------
		// エフェクトの先読み
		//
		// プレハブから写した値は持ち主ではないので、必ず取り直す。
		// 体力が減った瞬間に読み込みが走らないよう、ここで読み切って先読みもしておく
		//--------------------------------------------------------------------------
		a_world.PostDeserializeTask<Component::HPScaleEffectComponent>(
			"HPScaleEffectFixupSystem",
			RunHPScaleFixup
		);

		//--------------------------------------------------------------------------
		// [PostUpdate] 体力を見て、番が来た箇所からエフェクトを出す
		//
		// 生成の予約をするのでメインスレッドで回す
		//--------------------------------------------------------------------------
		a_world.ActiveTask<
			Component::HPScaleEffectComponent,
			const Component::HealthComponent,
			const Component::ModelComponent,
			const Component::AnimatorComponent,
			const Component::WorldMatrixComponent>(
			Engine::ECS::ESystemPhase::PostUpdate,
			"HPScaleEffectSystem",
			RunHPScaleEffect
		)
		// 順序 : 減った後の体力を見る
		.After({ "HealthSystem" })
		// 絞り込みに使わない読み : 親子の深さ(付けて出すエフェクトの親として)
		.Reads<Engine::ECS::HierarchyComponent>()
		// アニメーターが組んだノードのポーズ
		.ReadsResource<Engine::Pool::ItemPool<Engine::Graphics::Animation::AnimatorInstance>, Engine::Pool::RangePool<Engine::Resource::NodePoseMatrix>>();

		//--------------------------------------------------------------------------
		// [PostUpdate] 煙の軌道の片付け
		//
		// 軌道は出しっぱなしで自分からは終わらない。親が死んだ・居なくなったら止めて消す
		// (出した粒はワールド空間なので、消しても寿命まで残る)
		//--------------------------------------------------------------------------
		a_world.ActiveTask<const Component::HPScaleSmokeTrailTag, const Engine::ECS::HierarchyComponent, Component::EffectPlayRequestComponent>(
			Engine::ECS::ESystemPhase::PostUpdate,
			"HPScaleSmokeTrailSystem",
			RunSmokeTrailCleanup
		)
		// 順序 : 死亡は HealthSystem が書く
		.After({ "HealthSystem" })
		// 絞り込みに使わない読み : 親の体力
		.Reads<Component::HealthComponent>();
	}
}
