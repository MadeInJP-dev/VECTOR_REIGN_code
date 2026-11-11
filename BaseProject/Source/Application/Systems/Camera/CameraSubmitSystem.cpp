#include "CameraSubmitSystem.h"

#include "Engine/ECS/World/World.h"

#include "Engine/ECS/Components/Lifecycle/PostDeserializeTag.h"
#include "Application/Components/Camera/CameraTag.h"
#include "Application/Components/Transform/WorldMatrixComponent.h"
#include "Application/Components/Camera/CameraParamComponent.h"
#include "Application/Components/Camera/FocusParamComponent.h"
#include "Application/Components/Camera/RadialBlurComponent.h"
#include "Application/Components/Camera/RadialBlurStateComponent.h"
#include "Application/Components/Camera/FishEyeComponent.h"
#include "Application/Components/Camera/ProjMatComponent.h"

#include "Application/WorldResource/SingletonEntityResource.h"
#include "Application/WorldResource/CameraShakeResource.h"

#include "Engine/Graphics/Frame/RenderContext/RenderContext.h"
#include "Engine/Graphics/GraphicsEngine.h"
#include "Engine/Graphics/Frame/SceneView/CameraEffectData.h"

namespace App::System
{
	namespace
	{
		/// <summary>
		/// 読み込んだカメラの描画構成のハンドルを取り直す
		/// </summary>
		void RunCameraPipelineFixup(
			Engine::ECS::Chunk* /*a_pChunk*/,
			uint32_t a_count,
			const Engine::ECS::SystemContext& a_ctx,
			std::span<Component::CameraParamComponent> a_array)
		{
			for (uint32_t _i = 0; _i < a_count; ++_i)
			{
				Component::CameraParamComponent& _comp = a_array[_i];

				// 描画構成を指していないカメラは従来経路のまま
				if (_comp.pipelineGUID == Core::DEFAULT_GUID) continue;

				a_ctx.pServices->pResourceManager->LoadImmediate(_comp.pipelineHandle, _comp.pipelineGUID);
			}
		}

		/// <summary>
		/// ピント・ラジアルブラー・魚眼レンズの設定を SceneView へ送る
		/// </summary>
		void SubmitCameraEffects(const Engine::ECS::SystemContext& a_ctx, Engine::ECS::Entity a_camera, Engine::Graphics::GraphicsEngine* a_pGE)
		{
			//============================================================
			// 画面効果の設定
			//------------------------------------------------------------
			// ピントもラジアルブラーも魚眼レンズもカメラの持ち物なので、それぞれの
			// コンポーネントから送る。持っていないカメラもあるので、
			// あるときだけ送る。
			// (無いことを理由に打ち切ると、その設定を持たないカメラが
			//  ビュー/射影行列ごと設定されなくなってしまう。
			//  片方が無いだけでもう片方まで送られないのも同じ理由で不可)
			//
			// 未設定のフレームは GraphicsEngine 側でリセット済み = 効果なし。
			//============================================================

			// 被写界深度(DoF)
			if (a_ctx.pWorld->HasComponent<Component::FocusParamComponent>(a_camera))
			{
				if (const auto* _pFocus = a_ctx.pWorld->RefData<Component::FocusParamComponent>(a_camera))
				{
					Engine::Graphics::DoFOptionCB _dofCB = {};
					_dofCB.focusDistance	= _pFocus->focusDistance;
					_dofCB.focusRange		= _pFocus->focusRange;
					_dofCB.nearRange		= _pFocus->nearRange;
					_dofCB.farRange			= _pFocus->farRange;
					_dofCB.maxBlurRadius	= _pFocus->maxBlurRadius;
					_dofCB.enable			= _pFocus->enable ? 1 : 0;
					a_pGE->RefSceneView()->SetDoFData(_dofCB);
				}
			}

			// ラジアルブラー
			if (a_ctx.pWorld->HasComponent<Component::RadialBlurComponent>(a_camera))
			{
				const auto* _pRadial = a_ctx.pWorld->RefData<Component::RadialBlurComponent>(a_camera);
				const auto* _pRadialState = a_ctx.pWorld->RefData<Component::RadialBlurStateComponent>(a_camera);
				if (_pRadial && _pRadialState)
				{
					Engine::Graphics::RadialBlurOptionCB _radialCB = {};
					// 中心は震え(RadialBlurShakeSystem)のぶんずらす
					const Math::Vector2 _center = _pRadial->GetCenter(*_pRadialState);
					_radialCB.blurCenter	= { _center.x, _center.y };
					// 速度から作った量 + 常時掛かる量 + 震えのぶん。
					// 速度ぶんを書いているのは RadialBlurSpeedSystem、震えは RadialBlurShakeSystem(どちらも Camera帯)
					_radialCB.strength		= _pRadial->GetStrength(*_pRadialState);
					_radialCB.sampleCount	= _pRadial->sampleCount;
					_radialCB.radius		= _pRadial->radius;
					_radialCB.falloff		= _pRadial->falloff;
					_radialCB.enable		= _pRadial->IsActive(*_pRadialState) ? 1 : 0;
					a_pGE->RefSceneView()->SetRadialBlurData(_radialCB);
				}
			}

			// 魚眼レンズ
			if (a_ctx.pWorld->HasComponent<Component::FishEyeComponent>(a_camera))
			{
				if (const auto* _pFishEye = a_ctx.pWorld->RefData<Component::FishEyeComponent>(a_camera))
				{
					Engine::Graphics::FishEyeOptionCB _fishEyeCB = {};
					_fishEyeCB.center	= { _pFishEye->center.x, _pFishEye->center.y };
					_fishEyeCB.strength	= _pFishEye->strength;
					_fishEyeCB.enable	= _pFishEye->enable ? 1 : 0;
					a_pGE->RefSceneView()->SetFishEyeData(_fishEyeCB);
				}
			}
		}

		/// <summary>
		/// メインカメラのビュー/射影行列と画面効果を SceneView へ送る
		/// </summary>
		void RunSubmitMainCamera(const Engine::ECS::SystemContext& a_ctx)
		{
			if (!a_ctx.pWorld) return;
			if (!a_ctx.pWorld->HasResource<WorldResource::SingletonEntityResource>()) return;

			const auto& _singleton = a_ctx.pWorld->GetResource<WorldResource::SingletonEntityResource>();

			const Engine::ECS::Entity _camera = _singleton.mainCamera;
			if (_camera == Engine::ECS::Limits::INVALID_ENTITY) return;
			if (!a_ctx.pWorld->IsAliveEntity(_camera)) return;

			// 行列が無いカメラは送りようがない
			if (!a_ctx.pWorld->HasComponent<Component::ProjMatComponent>(_camera))		return;
			if (!a_ctx.pWorld->HasComponent<Component::WorldMatrixComponent>(_camera))	return;

			const auto* _pProjMat	= a_ctx.pWorld->RefData<Component::ProjMatComponent>(_camera);
			const auto* _pWorldMat	= a_ctx.pWorld->RefData<Component::WorldMatrixComponent>(_camera);
			if (!_pProjMat || !_pWorldMat) return;

			auto* _pGE = a_ctx.pServices->pGraphicsEngine;

			// 撃った反動などの揺れ(CameraShakeSystem)は描画へ送る行列にだけ掛ける
			const auto& _shake = a_ctx.pWorld->GetResource<WorldResource::CameraShakeResource>();
			_pGE->RefSceneView()->SetCameraMat(_shake.Apply(_pWorldMat->worldMat));
			_pGE->RefSceneView()->SetProjMat(_pProjMat->projMat);

			SubmitCameraEffects(a_ctx, _camera, _pGE);
		}

		/// <summary>
		/// 描画構成を持つカメラ全部を CameraPipelines へ送る
		/// </summary>
		void RunSubmitCameraPipelines(const Engine::ECS::SystemContext& a_ctx)
		{
			if (!a_ctx.pWorld) return;
			if (!a_ctx.pServices || !a_ctx.pServices->pGraphicsEngine) return;

			auto* _pGE = a_ctx.pServices->pGraphicsEngine;
			if (!_pGE) return;

			const auto& _shake = a_ctx.pWorld->GetResource<WorldResource::CameraShakeResource>();

			// 画面に出るカメラがどれかは CameraStartSystem が決めてある
			Engine::ECS::Entity _mainCamera = Engine::ECS::Limits::INVALID_ENTITY;
			if (a_ctx.pWorld->HasResource<WorldResource::SingletonEntityResource>())
			{
				_mainCamera = a_ctx.pWorld->RefResource<WorldResource::SingletonEntityResource>().mainCamera;
			}

			a_ctx.pWorld->ForEach<const Engine::ECS::ActiveTag, const Component::CameraTag, const Component::CameraParamComponent, const Component::ProjMatComponent, const Component::WorldMatrixComponent>(
				[&](
					Engine::ECS::Chunk*		a_pChunk,
					uint32_t							a_count,
					const Engine::ECS::ActiveTag*					/*a_tags*/,
					const Component::CameraTag*					/*a_camTagArray*/,
					const Component::CameraParamComponent*			a_camParamArray,
					const Component::ProjMatComponent*				a_projMatArray,
					const Component::WorldMatrixComponent*			a_worldMatArray
				)
				{
					for (uint32_t _i = 0; _i < a_count; ++_i)
					{
						const Component::CameraParamComponent& _param = a_camParamArray[_i];

						// 描画構成を持たないカメラは新経路に乗らない。
						// 従来のレンダーグラフだけが動く
						if (!_param.pipelineHandle.IsValid()) continue;

						const Engine::ECS::Entity _entity = a_pChunk->entityData[_i];

						Engine::Graphics::CameraSubmitDesc _desc = {};
						_desc.pWorld			= a_ctx.pWorld;
						_desc.entity			= static_cast<uint32_t>(_entity);
						_desc.pipelineHandle	= _param.pipelineHandle;
						_desc.worldMat			= a_worldMatArray[_i].worldMat;
						_desc.projMat			= a_projMatArray[_i].projMat;
						_desc.viewportWidth		= _param.viewportWidth;
						_desc.viewportHeight	= _param.viewportHeight;
						_desc.order				= _param.renderOrder;
						_desc.isMain			= (_entity == _mainCamera);

						// 揺れ(CameraShakeSystem)は映しているカメラにだけ掛ける
						if (_desc.isMain) _desc.worldMat = _shake.Apply(_desc.worldMat);

						_pGE->RefCameraPipelines()->SubmitCamera(_desc);
					}
				}
			);
		}
	}

	void CameraSubmitSystem::Init(Engine::ECS::World& a_world)
	{
		//--------------------------------------------------------------------------
		// 読み込んだカメラの描画構成のハンドルを取り直す
		//
		// 保存されるのは GUID だけなので、ハンドルはここで確保する。
		// (エディターのインスペクターから選んだ場合は、その場でハンドルまで入るのでここは通らない)
		//--------------------------------------------------------------------------
		a_world.PostDeserializeTask<Component::CameraParamComponent>(
			"CameraSubmitSystem_Fixup",
			RunCameraPipelineFixup
		);

		//--------------------------------------------------------------------------
		// メインカメラ : ビュー/射影行列と画面効果を SceneView へ
		//
		// どのカメラで映すかは CameraStartSystem が決めて
		// SingletonEntityResource.mainCamera に置いてあるので、ここでは探さずに引くだけ。
		//--------------------------------------------------------------------------
		a_world.CustomTask(
			Engine::ECS::ESystemPhase::PreDraw,
			"CameraSubmitSystem_Main",
			Engine::ECS::ReadList<Component::CameraTag, Component::ProjMatComponent, Component::WorldMatrixComponent, Component::FocusParamComponent, Component::RadialBlurComponent, Component::RadialBlurStateComponent, Component::FishEyeComponent>{},
			Engine::ECS::WriteList<>{},
			RunSubmitMainCamera
		)
		.ReadsResource<WorldResource::SingletonEntityResource, WorldResource::CameraShakeResource>();

		//--------------------------------------------------------------------------
		// 描画構成を持つカメラ全部 : CameraPipelines へ
		//
		// 積まれなかったカメラは GraphicsEngine 側でフレームの終わりに捨てられるので、
		// 毎フレーム送り直すこと。
		//--------------------------------------------------------------------------
		a_world.CustomTask(
			Engine::ECS::ESystemPhase::PreDraw,
			"CameraSubmitSystem_Pipeline",
			Engine::ECS::ReadList<Component::CameraTag, Component::CameraParamComponent, Component::ProjMatComponent, Component::WorldMatrixComponent>{},
			Engine::ECS::WriteList<>{},
			RunSubmitCameraPipelines
		)
		.ReadsResource<WorldResource::SingletonEntityResource, WorldResource::CameraShakeResource>();
	}
}
