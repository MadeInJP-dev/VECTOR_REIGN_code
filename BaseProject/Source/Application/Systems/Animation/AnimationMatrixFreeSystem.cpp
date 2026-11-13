#include "AnimationMatrixFreeSystem.h"
#include "Engine/ECS/World/World.h"

#include "Engine/Resource/Manager/ResourceManager/ResourceManager.h"

#include "Application/Components/Render/ModelComponent.h"
#include "Application/Components/Render/DynamicRaytracingComponent.h"

#include "Engine/Graphics/GraphicsEngine.h"
#include "Engine/Graphics/Frame/MeshBufferAllocator/MeshBufferAllocator.h"
#include "Engine/Graphics/Raytracing/DynamicRaytracingData.h"

namespace App::System
{
	void AnimationMatrixFreeSystem::Init(Engine::ECS::World& a_world)
	{
		a_world.ReleaseTask<const Component::ModelComponent, Component::DynamicRaytracingComponent>(
			"AnimationMatrixFreeSystem",
			[](
				Engine::ECS::Chunk* /*a_pChunk*/,
				uint32_t a_count,
				const Engine::ECS::SystemContext& a_ctx,
				const Component::ModelComponent* /*a_pModelArray*/,
				Component::DynamicRaytracingComponent* a_rayArray
			)
			{
				// ハンドルの登録
				auto* _pGE = a_ctx.pServices->pGraphicsEngine;
				ENGINE_ERRLOG(_pGE, "メッシュ解放時にGraphicsEngineが存在しません");

				// メガバッファにアロケート
				auto* _pMeshBufferAllocator = _pGE->RefMeshBufferAllocator();
				ENGINE_ERRLOG(_pMeshBufferAllocator, "メッシュ解放時にメッシュバッファアロケーターが存在しません");

				for (size_t _i = 0; _i < a_count; ++_i)
				{
					Component::DynamicRaytracingComponent& _rayComp = a_rayArray[_i];
					// ポーズの範囲はアニメーターのインスタンスが持ち、AnimatorFreeSystem がインスタンスと一緒に返す

					// アニメーション用頂点データの解放
					auto& _dynamicRaytracingData = a_ctx.pWorld->RefResource<Engine::Pool::ItemPool<Engine::Graphics::Raytracing::DynamicRaytracingData>>();
					auto* _pAnimData = _dynamicRaytracingData.Ref(_rayComp.dynamicInstanceHandle);
					if (!_pAnimData) continue;

					// メッシュデータのハンドル解放
					for (auto& _data : _pAnimData->meshDataVec)
					{
						_data.instanceBLAS.Release();
						_pMeshBufferAllocator->ReserveFreeAnimatedVertex(_data.animatedVertexHandle);
					}

					// ダイナミックデータの解放
					_dynamicRaytracingData.Remove(_rayComp.dynamicInstanceHandle);
					_rayComp = {};
					ENGINE_LOG("アニメーションデータの解放");
				}
			}
		);
	}
}
