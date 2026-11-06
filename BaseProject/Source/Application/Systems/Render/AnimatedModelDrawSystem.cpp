#include "AnimatedModelDrawSystem.h"

#include "Application/ECS/World/APPWorld.h"
#include "Engine/MainEngine.h"
#include "Engine/Graphics/GraphicsEngine.h"
#include "Engine/Graphics/Raytracing/RayEngine.h"

#include "Application/Components/Transform/WorldMatrixComponent.h"
#include "Application/Components/Render/ModelComponent.h"
#include "Application/Components/Render/MaterialOverrideComponent.h"
#include "Application/Components/Render/RayTag.h"
#include "Application/Components/Render/DynamicRaytracingComponent.h"
#include "Application/Components/Animation/SkeletonPoseComponent.h"
#include "Application/Components/Animation/NodePoseComponent.h"

namespace App::System
{
	//==========================================================================================
	// AnimatedModelDrawSystem
	//
	// アニメーションするモデル(ボーン行列・ノード姿勢・レイトレ用の頂点領域を持つもの)を描画へ積む。
	//   ・GPU スキニング + ラスタライズ : DrawSubmitter
	//   ・レイトレ(RayTag を持つもの)   : RayEngine のワールド
	//
	// 以前は SkinningRegisterSystem(スキニング)・AnimationOptionalDrawSystem(描画)・
	// RegisterAnimatedRayWorldSystem(レイトレ)の3つに分かれていた。前の2つは絞り込みが同じなので
	// 1体ずつ続けて積む(どちらもワールドごとのボーンの土台を引くだけで、積む順には依存しない)。
	//
	// 頂点領域とBLASは描画の前(BaseScene::Draw の ProcessDynamicRaytracingInit)で用意済み。
	// DrawSubmitter / RayEngine はスレッド安全でないので、どちらもメインスレッドで回す。
	//==========================================================================================
	void AnimatedModelDrawSystem::Init(App::ECS::APPWorld& a_world)
	{
		//--------------------------------------------------------------------------
		// GPU スキニング + ラスタライズ
		//--------------------------------------------------------------------------
		a_world.ActiveTask<
			const Component::WorldMatrixComponent,
			const Component::ModelComponent,
			const Component::SkeletonPoseComponent,
			const Component::DynamicRaytracingComponent,
			const Component::NodePoseComponent
		>(
			Engine::ECS::ESystemType::Draw,
			"AnimatedModelDrawSystem",
			[](
				Engine::ECS::Chunk* a_pChunk,
				uint32_t a_count,
				const Engine::ECS::SystemContext& a_ctx,
				Component::ActiveTag* /*a_tags*/,
				const Component::WorldMatrixComponent* a_worldMatArray,
				const Component::ModelComponent* a_modelArray,
				const Component::SkeletonPoseComponent* a_skeletonArray,
				const Component::DynamicRaytracingComponent* a_rayArray,
				const Component::NodePoseComponent* a_nodePoseArray
			)
			{
				auto* _pGE = a_ctx.pServices->pMainEngine->RefGraphicsEngine();
				if (!_pGE) return;

				auto* _pSubmitter = _pGE->RefDrawSubmitter();

				// マテリアルの差し替え(付いていないアーキタイプでは nullptr)
				const auto* _pOverrides = a_ctx.pWorld->RefComponentArray<Component::MaterialOverrideComponent>(a_pChunk);

				for (uint32_t _i = 0; _i < a_count; ++_i)
				{
					const Component::ModelComponent& _modelComp = a_modelArray[_i];

					// GPU スキニング(ボーン行列 → アニメーション後の頂点)
					Engine::Graphics::GPUSkiningSubmitDesc _skinDesc = {};
					_skinDesc.pWorld         = a_ctx.pWorld;
					_skinDesc.modelHandle    = _modelComp.handle;
					_skinDesc.boneHandle     = a_skeletonArray[_i].skeletonPoseHandle;
					_skinDesc.nodeposeHandle = a_nodePoseArray[_i].nodePoseHandle;
					_skinDesc.rtAnimHandle   = a_rayArray[_i].dynamicInstanceHandle;
					_pSubmitter->SubmitSkinning(_skinDesc);

					// 描画。色設定はアニメーションしないモデルと同じくコンポーネントから渡す
					Engine::Graphics::AnimationModelSubmitDesc _drawDesc = {};
					_drawDesc.pWorld         = a_ctx.pWorld;
					_drawDesc.modelHandle    = _modelComp.handle;
					_drawDesc.worldMat       = a_worldMatArray[_i].worldMat;
					_drawDesc.boneHandle     = a_skeletonArray[_i].skeletonPoseHandle;
					_drawDesc.nodeposeHandle = a_nodePoseArray[_i].nodePoseHandle;
					_drawDesc.rtAnimHandle   = a_rayArray[_i].dynamicInstanceHandle;
					_drawDesc.colorScale     = _modelComp.colorScale;
					_drawDesc.emissiveScale  = _modelComp.emissiveScale;
					_drawDesc.bloomAdd       = _modelComp.GetEmissiveAdd();
					_drawDesc.fade           = _modelComp.fade;
					_drawDesc.materialOverrides = _pOverrides ? _pOverrides[_i].GetOverrides() : std::span<const Engine::Resource::MaterialSlotOverride>{};
					_pSubmitter->SubmitModel(_drawDesc);
				}
			}
		);

		//--------------------------------------------------------------------------
		// レイトレのワールドへ載せる(スキニング後の頂点で BLAS を組む)
		//--------------------------------------------------------------------------
		a_world.ActiveTask<
			const Component::RayTag,
			const Component::ModelComponent,
			const Component::WorldMatrixComponent,
			const Component::DynamicRaytracingComponent,
			const Component::NodePoseComponent,
			const Component::SkeletonPoseComponent
		>(
			Engine::ECS::ESystemType::Draw,
			"AnimatedModelDrawSystem_Ray",
			[](
				Engine::ECS::Chunk* a_pChunk,
				uint32_t a_count,
				const Engine::ECS::SystemContext& a_ctx,
				Component::ActiveTag* /*a_tags*/,
				const Component::RayTag* /*a_rayTags*/,
				const Component::ModelComponent* a_modelArray,
				const Component::WorldMatrixComponent* a_worldMatArray,
				const Component::DynamicRaytracingComponent* a_rayArray,
				const Component::NodePoseComponent* a_nodePoseArray,
				const Component::SkeletonPoseComponent* /*a_skeletonArray*/
			)
			{
				// マテリアルの差し替え(付いていないアーキタイプでは nullptr)
				const auto* _pOverrides = a_ctx.pWorld->RefComponentArray<Component::MaterialOverrideComponent>(a_pChunk);

				for (uint32_t _i = 0; _i < a_count; ++_i)
				{
					const Component::ModelComponent& _modelComp = a_modelArray[_i];
					if (!a_ctx.pServices->pResourceManager->Get(_modelComp.handle)) continue;

					a_ctx.pServices->pRayEngine->RegisterSkinningModel(
						*a_ctx.pWorld,
						a_worldMatArray[_i].worldMat,
						_modelComp.handle,
						a_rayArray[_i].dynamicInstanceHandle,
						a_nodePoseArray[_i].nodePoseHandle,
						_modelComp.colorScale,
						_modelComp.emissiveScale,
						_modelComp.GetEmissiveAdd(),
						_pOverrides ? _pOverrides[_i].GetOverrides() : std::span<const Engine::Resource::MaterialSlotOverride>{}
					);
				}
			}
		);
	}
}
