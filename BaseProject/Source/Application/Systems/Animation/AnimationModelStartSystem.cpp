#include "AnimationModelStartSystem.h"

#include "Engine/ECS/World/World.h"

#include "Engine/Resource/Manager/ResourceManager/ResourceManager.h"

#include "Application/Components/Render/ModelComponent.h"
#include "Application/Components/Animation/AnimatorComponent.h"
#include "Application/Components/Render/DynamicRaytracingComponent.h"
#include "Engine/Graphics/Raytracing/DynamicRaytracingData.h"
#include "Engine/Graphics/Animation/AnimatorInstance/AnimatorInstance.h"
#include "Engine/Graphics/Animation/Animator/IO/LegacyAnimatorCache.h"
#include "Application/Components/Animation/UpperAnimatorComponent.h"

namespace App::System
{
	namespace
	{
		using NodePosePool = Engine::Pool::RangePool<Engine::Resource::NodePoseMatrix>;
		using BonePool = Engine::Pool::RangePool<Engine::Resource::BoneMatrix>;
		using InstancePool = Engine::Pool::ItemPool<Engine::Graphics::Animation::AnimatorInstance>;

		/// <summary>
		/// 設計図の無いエンティティに使う、空のアニメーター(レイヤーもポーズ処理も持たない)
		/// </summary>
		/// <remarks>
		/// インスタンスはバインドポーズのまま world とボーン行列を組むので、
		/// 設計図の無いエンティティもほかと同じくインスタンス経由で描ける。読むだけなので共有してよい
		/// </remarks>
		/// <returns>空のアニメーター</returns>
		const Engine::Graphics::Animation::Animator& GetBindPoseAnimator()
		{
			static const Engine::Graphics::Animation::Animator s_animator;
			return s_animator;
		}

		/// <summary>
		/// アニメーターを選ぶ : 旧アセット(と上半身の UpperAnimatorComponent)から LegacyAnimatorCache で引く。
		/// 無い・読めない・モデルが違うときは空のアニメーター
		/// </summary>
		/// <param name="a_ctx">システムの文脈</param>
		/// <param name="a_entity">エンティティ(上半身のレイヤーを引く)</param>
		/// <param name="a_animComp">アニメーター</param>
		/// <param name="a_modelGUID">エンティティのモデルの GUID(アニメーターの参照モデルと一致するかを見る)</param>
		/// <returns>使うアニメーター</returns>
		const Engine::Graphics::Animation::Animator& SelectAnimator(
			const Engine::ECS::SystemContext& a_ctx,
			const Engine::ECS::Entity& a_entity,
			const Component::AnimatorComponent& a_animComp,
			const Core::GUID& a_modelGUID)
		{
			Core::GUID _upperGUID = {};
			UINT _upperMaskHash = 0;
			float _upperWeight = 1.0f;
			if (const auto* _pUpper = a_ctx.pWorld->RefData<Component::UpperAnimatorComponent>(a_entity))
			{
				_upperGUID = _pUpper->layer.animatorGUID;
				_upperMaskHash = _pUpper->layer.boneMaskHash;
				_upperWeight = _pUpper->weight;
			}

			auto& _cache = a_ctx.pWorld->RefResource<Engine::Graphics::Animation::LegacyAnimatorCache>();
			const auto* _pAnimator = _cache.Request(*a_ctx.pServices->pResourceManager, a_animComp.baseLayer.animatorGUID, _upperGUID, _upperMaskHash, _upperWeight);
			if (!_pAnimator) return GetBindPoseAnimator();

			// アニメーターはモデル依存(ノードの番号・ボーンレイヤー)なので、違うモデルでは動かさない
			if (!(_pAnimator->GetModelGUID() == a_modelGUID))
			{
				ENGINE_ERROR("[Animator] %s の参照モデルとエンティティのモデルが違うので動かしません", _pAnimator->GetName().c_str());
				return GetBindPoseAnimator();
			}
			return *_pAnimator;
		}

		/// <summary>
		/// アニメーターのインスタンスを作る(ポーズの範囲もインスタンスが取る)
		/// </summary>
		/// <remarks>
		/// エンティティを写したときに前のハンドルが残っていても共有しないよう、必ず新しく作る
		/// </remarks>
		/// <param name="a_ctx">システムの文脈</param>
		/// <param name="a_entity">エンティティ</param>
		/// <param name="a_model">エンティティのモデル</param>
		/// <param name="a_modelGUID">エンティティのモデルの GUID</param>
		/// <param name="a_rAnimComp">アニメーター。インスタンスのハンドルと使うアニメーターを書く</param>
		void StartAnimatorInstance(
			const Engine::ECS::SystemContext& a_ctx,
			const Engine::ECS::Entity& a_entity,
			const Engine::Resource::Model& a_model,
			const Core::GUID& a_modelGUID,
			Component::AnimatorComponent& a_rAnimComp)
		{
			const Engine::Graphics::Animation::Animator& _animator = SelectAnimator(a_ctx, a_entity, a_rAnimComp, a_modelGUID);

			Engine::Graphics::Animation::AnimatorInstance _instance;
			_instance.Init(_animator, a_model, a_ctx.pWorld->RefResource<NodePosePool>(), a_ctx.pWorld->RefResource<BonePool>());

			a_rAnimComp.instanceHandle = a_ctx.pWorld->RefResource<InstancePool>().Add(std::move(_instance));
			a_rAnimComp.pAnimator = &_animator;
		}
	}

	void AnimationModelStartSystem::Init(Engine::ECS::World& a_world)
	{
		a_world.StartTask<const Component::ModelComponent, Component::AnimatorComponent, Component::DynamicRaytracingComponent>(
			// StartTag を見るので Start フェーズで回す。
			// アニメーターとポーズ領域を確保する側なので、これを使う
			// AttachmentNodeLinkSystem / AdditivePoseLinkSystem より先に登録しておくこと
			// (互いに読み書きが噛み合わないため、順序は登録順で決まる)
			"AnimationModelStartSystem",
			[](
				Engine::ECS::Chunk* a_pChunk,
				uint32_t a_count,
				const Engine::ECS::SystemContext& a_ctx,
				const Component::ModelComponent* a_pModelArray,
				Component::AnimatorComponent* a_animatorArray,
				Component::DynamicRaytracingComponent* a_rayArray
			)
			{
				for (size_t _i = 0; _i < a_count; ++_i)
				{
					const Component::ModelComponent& _modelComp = a_pModelArray[_i];
					Component::DynamicRaytracingComponent& _rayComp = a_rayArray[_i];

					// モデル取得
					auto* _pModel = a_ctx.pServices->pResourceManager->Get(_modelComp.handle);
					if (!_pModel) continue;

					// アニメーターのインスタンス(ポーズの範囲もインスタンスが取る)。
					// 設計図が無ければ空のアニメーターで、バインドポーズのまま描く
					StartAnimatorInstance(a_ctx, a_pChunk->entityData[_i], *_pModel, _modelComp.modelGUID, a_animatorArray[_i]);

					// BLASインスタンス確保
					auto& _dynamicInstancePool = 
						a_ctx.pWorld->RefResource<Engine::Pool::ItemPool<Engine::Graphics::Raytracing::DynamicRaytracingData>>();

					// 空で生成
					Engine::Graphics::Raytracing::DynamicRaytracingData _resource = {};
					_rayComp.dynamicInstanceHandle = _dynamicInstancePool.Add(std::move(_resource));

					// GPU処理のため遅延生成用命令
					auto& _initRequestVec = a_ctx.pWorld->RefResource<std::vector<Engine::Graphics::Raytracing::DynamicRaytracingInitRequest>>();
					Engine::Graphics::Raytracing::DynamicRaytracingInitRequest _req = {};
					_req.dynamicInstanceHandle = _rayComp.dynamicInstanceHandle;
					_req.modelHandle = _modelComp.handle;
					_initRequestVec.push_back(_req);
				}
			}
		)
		// 絞り込みに使わない読み : 上に重ねるレイヤー(持っていれば)
		.Reads<Component::UpperAnimatorComponent>()
		.WritesResource<InstancePool, Engine::Graphics::Animation::LegacyAnimatorCache, NodePosePool, BonePool>();
	}
}
