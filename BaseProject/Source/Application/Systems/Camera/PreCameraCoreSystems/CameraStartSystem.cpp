#include "CameraStartSystem.h"

#include "Engine/ECS/World/World.h"

#include "Application/Components/Camera/ProjMatComponent.h"
#include "Application/Components/Camera/CameraParamComponent.h"

#include "Engine/ECS/Components/Lifecycle/StartTag.h"

#include "Engine/Graphics/Frame/RenderContext/RenderContext.h"

#include "Engine/Graphics/GraphicsEngine.h"

#include "Engine/ECS/Components/GUIDComponent.h"

#include "Application/WorldResource/SingletonEntityResource.h"

namespace App::System
{
	namespace
	{
		/// <summary>
		/// シーンの指定から、映すカメラを決めて SingletonEntityResource へ置く
		/// </summary>
		/// <remarks>
		/// シーンに保存された mainCameraGUID を優先する。GUID を持たない古いシーンでは
		/// 動き出したカメラのうち、最初に isActive が立っているものを使う。
		/// 映すカメラが変わるのはシーンの開始と切り替えのときだけなので、毎フレームは探さない
		/// </remarks>
		void DecideMainCamera(
			Engine::ECS::World& a_world,
			Engine::ECS::Chunk* a_pChunk,
			uint32_t a_count,
			const Component::CameraParamComponent* a_camParamArray)
		{
			if (!a_world.HasResource<WorldResource::SingletonEntityResource>()) return;
			auto& _singleton = a_world.RefResource<WorldResource::SingletonEntityResource>();

			const Engine::ECS::Entity _saved = a_world.GetEntity(_singleton.mainCameraGUID);
			if (_saved != Engine::ECS::Limits::INVALID_ENTITY)
			{
				_singleton.mainCamera = _saved;
				return;
			}

			if (_singleton.HasMainCamera() && a_world.IsAliveEntity(_singleton.mainCamera)) return;

			_singleton.mainCamera = Engine::ECS::Limits::INVALID_ENTITY;
			for (uint32_t _i = 0; _i < a_count; ++_i)
			{
				if (!a_camParamArray[_i].isActive) continue;

				_singleton.mainCamera = a_pChunk->entityData[_i];
				return;
			}
		}
	}

	void CameraStartSystem::Init(Engine::ECS::World& a_world)
	{
		a_world.StartTask<Component::CameraParamComponent,Component::ProjMatComponent>(
			"CameraStartSystem",
			[](
				Engine::ECS::Chunk* a_pChunk,
				uint32_t a_count,
				const Engine::ECS::SystemContext& a_ctx,
				Component::CameraParamComponent* a_camParamArray,
				Component::ProjMatComponent* a_projMatArray
			)
			{
				// アスペクトはウィンドウ設定から取る(持ち主はエンジン。サービスで受け取る)
				if (!a_ctx.pServices || !a_ctx.pServices->pGraphicsEngine) return;
				const auto* _pGraphicsEngine = a_ctx.pServices->pGraphicsEngine;

				for (size_t _i = 0; _i < a_count; ++_i)
				{
					Component::CameraParamComponent& _camParamComp = a_camParamArray[_i];
					Component::ProjMatComponent& _projMatComp = a_projMatArray[_i];

					// カメラパラメーターの初期化
					_camParamComp.aspectRatio = static_cast<float>(_pGraphicsEngine->GetRenderWidth()) / static_cast<float>(_pGraphicsEngine->GetRenderHeight());

					// プロジェクション行列の作成
					_projMatComp.projMat = Math::Matrix::CreatePerspectiveFieldOfView(
						DirectX::XMConvertToRadians(_camParamComp.GetFovY()),
						_camParamComp.aspectRatio,
						_camParamComp.nearZ,
						_camParamComp.farZ
					);
				}

				DecideMainCamera(*a_ctx.pWorld, a_pChunk, a_count, a_camParamArray);
			}
		)
		// 絞り込みに使わない読み : GUID からカメラを引く
		.Reads<Engine::ECS::GUIDComponent>()
		// 答え(メインカメラ)の置き場
		.WritesResource<WorldResource::SingletonEntityResource>();
	}
}
