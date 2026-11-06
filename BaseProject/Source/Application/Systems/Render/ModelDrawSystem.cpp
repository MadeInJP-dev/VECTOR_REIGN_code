#include "ModelDrawSystem.h"

#include "Application/ECS/World/APPWorld.h"
#include "Engine/MainEngine.h"
#include "Engine/Graphics/GraphicsEngine.h"
#include "Engine/Graphics/Raytracing/RayEngine.h"

#include "Application/Components/Transform/WorldMatrixComponent.h"
#include "Application/Components/Render/ModelComponent.h"
#include "Application/Components/Render/MaterialOverrideComponent.h"
#include "Application/Components/Render/RayTag.h"
#include "Application/Components/Animation/AnimatorComponent.h"

namespace App::System
{
	//==========================================================================================
	// ModelDrawSystem
	//
	// アニメーションしないモデルを描画へ積む。
	//   ・ラスタライズ   : ワールド行列とモデルを持つもの全部 → DrawSubmitter
	//   ・レイトレ       : そのうち RayTag を持つもの → RayEngine のワールド
	//
	// 以前は StaticObjectDrawSystem(前フレームの行列を持たないもの)と
	// DynamicObjectDrawSystem(持つもの)に分かれていたが、どちらも前フレームの行列を
	// 渡しておらず中身が同じだったので1つにした。レイトレの登録(RegisterRayWorldSystem)も
	// 同じものを見るのでここへまとめた。
	//
	// DrawSubmitter / RayEngine はスレッド安全でないので、どちらもメインスレッドで回す。
	//==========================================================================================
	void ModelDrawSystem::Init(App::ECS::APPWorld& a_world)
	{
		//--------------------------------------------------------------------------
		// ラスタライズ
		//--------------------------------------------------------------------------
		a_world.ActiveTask<const Component::WorldMatrixComponent, const Component::ModelComponent>(
			Engine::ECS::ESystemType::Draw,
			"ModelDrawSystem",
			[](
				Engine::ECS::Chunk* a_pChunk,
				uint32_t a_count,
				const Engine::ECS::SystemContext& a_ctx,
				Component::ActiveTag* /*a_tags*/,
				const Component::WorldMatrixComponent* a_worldMatArray,
				const Component::ModelComponent* a_modelArray
			)
			{
				auto* _pGE = a_ctx.pServices->pMainEngine->RefGraphicsEngine();
				if (!_pGE) return;

				// マテリアルの差し替え(付いていないアーキタイプでは nullptr)
				const auto* _pOverrides = a_ctx.pWorld->RefComponentArray<Component::MaterialOverrideComponent>(a_pChunk);

				for (uint32_t _i = 0; _i < a_count; ++_i)
				{
					const Component::ModelComponent& _modelComp = a_modelArray[_i];

					// 前フレームの行列(PreviousWorldMatrixComponent)はまだ渡していない(止まっている扱い)
					Engine::Graphics::ModelSubmitDesc _desc = {};
					_desc.pWorld        = a_ctx.pWorld;
					_desc.modelHandle   = _modelComp.handle;
					_desc.worldMat      = a_worldMatArray[_i].worldMat;
					_desc.colorScale    = _modelComp.colorScale;
					_desc.emissiveScale = _modelComp.emissiveScale;
					_desc.bloomAdd      = _modelComp.GetEmissiveAdd();
					_desc.fade          = _modelComp.fade;
					_desc.materialOverrides = _pOverrides ? _pOverrides[_i].GetOverrides() : std::span<const Engine::Resource::MaterialSlotOverride>{};
					_pGE->RefDrawSubmitter()->SubmitModel(_desc);
				}
			},
			Engine::ECS::Exclude<Component::AnimatorComponent>()
		);

		//--------------------------------------------------------------------------
		// レイトレのワールドへ載せる
		//--------------------------------------------------------------------------
		a_world.ActiveTask<const Component::RayTag, const Component::ModelComponent, const Component::WorldMatrixComponent>(
			Engine::ECS::ESystemType::Draw,
			"ModelDrawSystem_Ray",
			[](
				Engine::ECS::Chunk* a_pChunk,
				uint32_t a_count,
				const Engine::ECS::SystemContext& a_ctx,
				Component::ActiveTag* /*a_tags*/,
				const Component::RayTag* /*a_rayTags*/,
				const Component::ModelComponent* a_modelArray,
				const Component::WorldMatrixComponent* a_worldMatArray
			)
			{
				// マテリアルの差し替え(付いていないアーキタイプでは nullptr)
				const auto* _pOverrides = a_ctx.pWorld->RefComponentArray<Component::MaterialOverrideComponent>(a_pChunk);

				for (uint32_t _i = 0; _i < a_count; ++_i)
				{
					const Component::ModelComponent& _modelComp = a_modelArray[_i];

					a_ctx.pServices->pRayEngine->RegisterModel(
						a_worldMatArray[_i].worldMat,
						_modelComp.handle,
						_modelComp.colorScale,
						_modelComp.emissiveScale,
						_modelComp.GetEmissiveAdd(),
						_pOverrides ? _pOverrides[_i].GetOverrides() : std::span<const Engine::Resource::MaterialSlotOverride>{}
					);
				}
			},
			Engine::ECS::Exclude<Component::AnimatorComponent>()
		);
	}
}
