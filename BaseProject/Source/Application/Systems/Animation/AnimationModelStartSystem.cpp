#include "AnimationModelStartSystem.h"

#include "Engine/ECS/World/World.h"

#include "Engine/Resource/Manager/ResourceManager/ResourceManager.h"

#include "Application/Components/Render/ModelComponent.h"
#include "Application/Components/Animation/AnimatorComponent.h"
#include "Application/Components/Render/DynamicRaytracingComponent.h"
#include "Application/Components/Animation/NodePoseComponent.h"
#include "Application/Components/Animation/SkeletonPoseComponent.h"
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
		/// アニメーターのインスタンスを作り、ポーズの範囲をインスタンスのものにする
		/// </summary>
		/// <remarks>
		/// 移行の間は旧アセット(と上半身の UpperAnimatorComponent)を LegacyAnimatorCache で変換して使う。
		/// エンティティを写したときに前のハンドルが残っていても共有しないよう、必ず新しく作る
		/// </remarks>
		/// <param name="a_ctx">システムの文脈</param>
		/// <param name="a_entity">エンティティ(上半身のレイヤーを引く)</param>
		/// <param name="a_model">エンティティのモデル</param>
		/// <param name="a_modelGUID">エンティティのモデルの GUID(アニメーターの参照モデルと一致するかを見る)</param>
		/// <param name="a_rAnimComp">アニメーター。インスタンスのハンドルと変換したアニメーターを書く</param>
		/// <param name="a_rNodeComp">ノードポーズ。インスタンスの範囲を入れる</param>
		/// <param name="a_rPoseComp">ボーン行列。インスタンスの範囲を入れる</param>
		/// <returns>作れたら true。アニメーターが無い・読めない・モデルが違うときは false</returns>
		bool StartAnimatorInstance(
			const Engine::ECS::SystemContext& a_ctx,
			const Engine::ECS::Entity& a_entity,
			const Engine::Resource::Model& a_model,
			const Core::GUID& a_modelGUID,
			Component::AnimatorComponent& a_rAnimComp,
			Component::NodePoseComponent& a_rNodeComp,
			Component::SkeletonPoseComponent& a_rPoseComp)
		{
			// 上に重ねるレイヤー(持っていれば)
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
			const auto* _pAnimator = _cache.Request(*a_ctx.pServices->pResourceManager, a_rAnimComp.baseLayer.animatorGUID, _upperGUID, _upperMaskHash, _upperWeight);
			if (!_pAnimator) return false;

			// アニメーターはモデル依存(ノードの番号・ボーンレイヤー)なので、違うモデルでは動かさない
			if (!(_pAnimator->GetModelGUID() == a_modelGUID))
			{
				ENGINE_ERROR("[Animator] %s の参照モデルとエンティティのモデルが違うので動かしません", _pAnimator->GetName().c_str());
				return false;
			}

			Engine::Graphics::Animation::AnimatorInstance _instance;
			_instance.Init(*_pAnimator, a_model, a_ctx.pWorld->RefResource<NodePosePool>(), a_ctx.pWorld->RefResource<BonePool>());

			a_rNodeComp.nodePoseHandle = _instance.GetNodePoseHandle();
			a_rPoseComp.skeletonPoseHandle = _instance.GetSkeletonPoseHandle();

			a_rAnimComp.instanceHandle = a_ctx.pWorld->RefResource<InstancePool>().Add(std::move(_instance));
			a_rAnimComp.pAnimator = _pAnimator;
			return true;
		}

		/// <summary>
		/// アニメーターを持たない(設計図が空の)エンティティ用に、ポーズの範囲だけ取ってバインドポーズで埋める
		/// </summary>
		/// <param name="a_ctx">システムの文脈</param>
		/// <param name="a_model">エンティティのモデル</param>
		/// <param name="a_rNodeComp">ノードポーズ</param>
		/// <param name="a_rPoseComp">ボーン行列</param>
		void AllocatePoseRanges(
			const Engine::ECS::SystemContext& a_ctx,
			const Engine::Resource::Model& a_model,
			Component::NodePoseComponent& a_rNodeComp,
			Component::SkeletonPoseComponent& a_rPoseComp)
		{
			auto& _nodePosePool = a_ctx.pWorld->RefResource<NodePosePool>();
			const auto& _nodes = a_model.GetOriginalNodeVec();
			a_rNodeComp.nodePoseHandle = _nodePosePool.AllocateRange(static_cast<uint32_t>(_nodes.size()));

			// local はバインドポーズで初期化する。
			// Identity にすると、アニメが触らないノードのバインド変換が消えて浮く原因になる
			auto _nodePoseVec = _nodePosePool.RefRange(a_rNodeComp.nodePoseHandle);
			for (size_t _n = 0; _n < _nodePoseVec.size(); ++_n)
			{
				_nodePoseVec[_n].local = (_n < _nodes.size()) ? Math::Matrix(_nodes[_n].localTransform) : Math::Matrix::Identity();
				_nodePoseVec[_n].world = Math::Matrix::Identity();
			}

			auto& _boneMatPool = a_ctx.pWorld->RefResource<BonePool>();
			a_rPoseComp.skeletonPoseHandle = _boneMatPool.AllocateRange(static_cast<uint32_t>(a_model.GetBoneNodeVec().size()));
			for (auto& _mat : _boneMatPool.RefRange(a_rPoseComp.skeletonPoseHandle))
			{
				_mat.mat = Math::Matrix::Identity();
			}
		}
	}

	void AnimationModelStartSystem::Init(Engine::ECS::World& a_world)
	{
		a_world.StartTask<const Component::ModelComponent, Component::AnimatorComponent, Component::NodePoseComponent, Component::SkeletonPoseComponent, Component::DynamicRaytracingComponent>(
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
				Component::NodePoseComponent* a_nodeArray,
				Component::SkeletonPoseComponent* a_poseArray,
				Component::DynamicRaytracingComponent* a_rayArray
			)
			{
				for (size_t _i = 0; _i < a_count; ++_i)
				{
					const Component::ModelComponent& _modelComp = a_pModelArray[_i];
					Component::DynamicRaytracingComponent& _rayComp = a_rayArray[_i];
					Component::NodePoseComponent& _nodeComp = a_nodeArray[_i];
					Component::SkeletonPoseComponent& _poseComp = a_poseArray[_i];

					// モデル取得
					auto* _pModel = a_ctx.pServices->pResourceManager->Get(_modelComp.handle);
					if (!_pModel) continue;

					// アニメーターのインスタンス(ポーズの範囲もインスタンスが取る)。
					// 設計図が無ければ、範囲だけ取ってバインドポーズで描く
					if (!StartAnimatorInstance(a_ctx, a_pChunk->entityData[_i], *_pModel, _modelComp.modelGUID, a_animatorArray[_i], _nodeComp, _poseComp))
					{
						AllocatePoseRanges(a_ctx, *_pModel, _nodeComp, _poseComp);
					}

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
