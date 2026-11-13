#include "AnimationModelStartSystem.h"

#include "Engine/ECS/World/World.h"

#include "Engine/Resource/Manager/ResourceManager/ResourceManager.h"

#include "Application/Components/Render/ModelComponent.h"
#include "Application/Components/Animation/AnimatorComponent.h"
#include "Application/Components/Render/DynamicRaytracingComponent.h"
#include "Engine/Graphics/Raytracing/DynamicRaytracingData.h"
#include "Engine/Graphics/Animation/AnimatorInstance/AnimatorInstance.h"

namespace App::System
{
	namespace
	{
		using NodePosePool = Engine::Pool::RangePool<Engine::Resource::NodePoseMatrix>;
		using BonePool = Engine::Pool::RangePool<Engine::Resource::BoneMatrix>;
		using InstancePool = Engine::Pool::ItemPool<Engine::Graphics::Animation::AnimatorInstance>;

		/// <summary>
		/// アニメーターのインスタンスを作る(ポーズの範囲もインスタンスが取る)
		/// </summary>
		/// <remarks>
		/// エンティティを写したときに前のハンドルが残っていても共有しないよう、必ず新しく作る
		/// </remarks>
		/// <param name="a_ctx">システムの文脈</param>
		/// <param name="a_model">エンティティのモデル</param>
		/// <param name="a_modelGUID">エンティティのモデルの GUID</param>
		/// <param name="a_rAnimComp">アニメーター。インスタンスのハンドルと使うアニメーターを書く</param>
		void StartAnimatorInstance(
			const Engine::ECS::SystemContext& a_ctx,
			const Engine::Resource::Model& a_model,
			const Core::GUID& a_modelGUID,
			Component::AnimatorComponent& a_rAnimComp)
		{
			bool _isModelMismatch = false;
			const Engine::Graphics::Animation::Animator& _animator = Component::SelectAnimator(*a_ctx.pServices->pResourceManager, a_rAnimComp, a_modelGUID, &_isModelMismatch);
			if (_isModelMismatch)
			{
				// アニメーターはモデル依存(ノードの番号・ボーンレイヤー)なので、違うモデルでは動かさない
				ENGINE_ERROR("[Animator] 参照モデルとエンティティのモデルが違うので動かしません");
			}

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
			// AttachmentNodeLinkSystem より先に登録しておくこと
			// (互いに読み書きが噛み合わないため、順序は登録順で決まる)
			"AnimationModelStartSystem",
			[](
				Engine::ECS::Chunk* /*a_pChunk*/,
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
					StartAnimatorInstance(a_ctx, *_pModel, _modelComp.modelGUID, a_animatorArray[_i]);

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
		.WritesResource<InstancePool, NodePosePool, BonePool>();
	}
}
