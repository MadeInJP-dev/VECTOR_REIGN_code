#include "AnimatedModelDrawSystem.h"

#include "Engine/ECS/World/World.h"
#include "Engine/Graphics/GraphicsEngine.h"
#include "Engine/Graphics/Raytracing/RayEngine.h"

#include "Application/Components/Transform/WorldMatrixComponent.h"
#include "Application/Components/Render/ModelComponent.h"
#include "Application/Components/Render/RayTag.h"
#include "Application/Components/Render/DynamicRaytracingComponent.h"
#include "Application/Components/Animation/AnimatorComponent.h"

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
	namespace
	{
		/// <summary>
		/// GPU スキニングのモデルをラスタライズへ積む
		/// </summary>
		void RunAnimatedModelDraw(
			Engine::ECS::Chunk* /*a_pChunk*/,
			uint32_t a_count,
			const Engine::ECS::SystemContext& a_ctx,
			std::span<const Component::WorldMatrixComponent> a_worldMatArray,
			std::span<const Component::ModelComponent> a_modelArray,
			std::span<const Component::DynamicRaytracingComponent> a_rayArray,
			std::span<const Component::AnimatorComponent> a_animatorArray)
		{
			auto* _pGE = a_ctx.pServices->pGraphicsEngine;
			if (!_pGE) return;

			auto* _pSubmitter = _pGE->RefDrawSubmitter();

			for (uint32_t _i = 0; _i < a_count; ++_i)
			{
				const Component::ModelComponent& _modelComp = a_modelArray[_i];

				// ポーズの範囲はアニメーターのインスタンスが持つ(まだ作られていなければ描かない)
				const auto* _pInstance = Component::FindAnimatorInstance(*a_ctx.pWorld, a_animatorArray[_i]);
				if (!_pInstance) continue;

				// GPU スキニング(ボーン行列 → アニメーション後の頂点)
				Engine::Graphics::GPUSkiningSubmitDesc _skinDesc = {};
				_skinDesc.pWorld         = a_ctx.pWorld;
				_skinDesc.modelHandle    = _modelComp.handle;
				_skinDesc.boneHandle     = _pInstance->GetSkeletonPoseHandle();
				_skinDesc.nodeposeHandle = _pInstance->GetNodePoseHandle();
				_skinDesc.rtAnimHandle   = a_rayArray[_i].dynamicInstanceHandle;
				_pSubmitter->SubmitSkinning(_skinDesc);

				// 描画。色設定はアニメーションしないモデルと同じくコンポーネントから渡す
				Engine::Graphics::AnimationModelSubmitDesc _drawDesc = {};
				_drawDesc.pWorld         = a_ctx.pWorld;
				_drawDesc.modelHandle    = _modelComp.handle;
				_drawDesc.worldMat       = a_worldMatArray[_i].worldMat;
				_drawDesc.boneHandle     = _pInstance->GetSkeletonPoseHandle();
				_drawDesc.nodeposeHandle = _pInstance->GetNodePoseHandle();
				_drawDesc.rtAnimHandle   = a_rayArray[_i].dynamicInstanceHandle;
				_drawDesc.colorScale     = _modelComp.colorScale;
				_drawDesc.emissiveScale  = _modelComp.emissiveScale;
				_drawDesc.bloomAdd       = _modelComp.GetEmissiveAdd();
				_drawDesc.fade           = _modelComp.fade;
				_pSubmitter->SubmitModel(_drawDesc);
			}
		}
	}

	void AnimatedModelDrawSystem::Init(Engine::ECS::World& a_world)
	{
		//--------------------------------------------------------------------------
		// GPU スキニング + ラスタライズ
		//--------------------------------------------------------------------------
		a_world.ActiveTask<
			const Component::WorldMatrixComponent,
			const Component::ModelComponent,
			const Component::DynamicRaytracingComponent,
			const Component::AnimatorComponent
		>(
			Engine::ECS::ESystemPhase::Draw,
			"AnimatedModelDrawSystem",
			RunAnimatedModelDraw
		)
		// アニメーターのインスタンス(ポーズの範囲のハンドル)
		.ReadsResource<Engine::Pool::ItemPool<Engine::Graphics::Animation::AnimatorInstance>>();

		//--------------------------------------------------------------------------
		// レイトレのワールドへ載せる(スキニング後の頂点で BLAS を組む)
		//--------------------------------------------------------------------------
		a_world.ActiveTask<
			const Component::RayTag,
			const Component::ModelComponent,
			const Component::WorldMatrixComponent,
			const Component::DynamicRaytracingComponent,
			const Component::AnimatorComponent
		>(
			Engine::ECS::ESystemPhase::Draw,
			"AnimatedModelDrawSystem_Ray",
			[](
				Engine::ECS::Chunk* /*a_pChunk*/,
				uint32_t a_count,
				const Engine::ECS::SystemContext& a_ctx,
				const Component::RayTag* /*a_rayTags*/,
				const Component::ModelComponent* a_modelArray,
				const Component::WorldMatrixComponent* a_worldMatArray,
				const Component::DynamicRaytracingComponent* a_rayArray,
				const Component::AnimatorComponent* a_animatorArray
			)
			{
				for (uint32_t _i = 0; _i < a_count; ++_i)
				{
					const Component::ModelComponent& _modelComp = a_modelArray[_i];
					if (!a_ctx.pServices->pResourceManager->Get(_modelComp.handle)) continue;

					const auto* _pInstance = Component::FindAnimatorInstance(*a_ctx.pWorld, a_animatorArray[_i]);
					if (!_pInstance) continue;

					a_ctx.pServices->pRayEngine->RegisterSkinningModel(
						*a_ctx.pWorld,
						a_worldMatArray[_i].worldMat,
						_modelComp.handle,
						a_rayArray[_i].dynamicInstanceHandle,
						_pInstance->GetNodePoseHandle(),
						_modelComp.colorScale,
						_modelComp.emissiveScale,
						_modelComp.GetEmissiveAdd()
					);
				}
			}
		)
		// アニメーターのインスタンス(ポーズの範囲のハンドル)
		.ReadsResource<Engine::Pool::ItemPool<Engine::Graphics::Animation::AnimatorInstance>>();
	}
}
