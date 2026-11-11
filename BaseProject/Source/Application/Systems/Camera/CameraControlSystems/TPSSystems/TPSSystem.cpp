#include "TPSSystem.h"

#include "Engine/ECS/World/World.h"

#include "Application/Components/Camera/FollowTargetComponent.h"
#include "Application/Components/Camera/TPSCameraStateComponent.h"
#include "Application/Components/Camera/CameraFovResponseComponent.h"
#include "Application/Components/Camera/CameraFocusTargetComponent.h"
#include "Application/Components/Camera/CameraParamComponent.h"
#include "Application/Components/Transform/LocalTransformComponent.h"
#include "Application/Components/Movement/LookAngleComponent.h"

#include "Application/Systems/Camera/CameraDamp.h"

namespace App::System
{
	//==========================================================================================
	// TPSSystem
	//
	// TPSカメラの画角を、ターゲットの速さに合わせて動かす。
	// 速いほど広角にして、周りの流れる速さでスピード感を出す。
	//
	// 速さ(currentSpeed01)は TPSCameraFollowSystem がなました値を使うので、その後に回る。
	// 追従は TPSCameraFollowSystem、デッドゾーンは CameraDeadZoneSystem、
	// 地形との判定は TPSCameraCollisionSystem が行う。
	//==========================================================================================
	namespace
	{
		/// <summary>
		/// 画角の上乗せぶんを追従させる
		/// </summary>
		void UpdateFov(const Component::CameraFovResponseComponent& a_fovResponse, Component::TPSCameraStateComponent& a_stat, Component::CameraParamComponent& a_camParam, float a_dt)
		{
			// 基準の画角(fovY)は触らず、上乗せ分だけを fovBoost へ書く。
			// 実際に射影行列を作り直すのは CameraProjUpdateSystem。
			// 毎フレーム作り直さずに済むよう、意味のある差が出たときだけ dirty にする
			const float _goalFovAdd = a_fovResponse.fovAddAtSpeed * a_stat.currentSpeed01;
			a_stat.currentFovAdd +=
				(_goalFovAdd - a_stat.currentFovAdd) * Camera::DampFactor(a_fovResponse.fovRate, a_dt);

			if (std::fabs(a_camParam.fovBoost - a_stat.currentFovAdd) > 0.01f)
			{
				a_camParam.fovBoost = a_stat.currentFovAdd;
				a_camParam.isDirty  = true;
			}
		}
	}

	void TPSSystem::Init(Engine::ECS::World& a_world)
	{
		a_world.ActiveEachTask<const Component::FollowTargetComponent, const Component::CameraFovResponseComponent, Component::TPSCameraStateComponent, Component::CameraParamComponent>(
			Engine::ECS::ESystemPhase::Camera,
			"TPSSystem",
			[](
				Engine::ECS::Entity /*a_self*/,
				const Engine::ECS::SystemContext& a_ctx,
				const Component::FollowTargetComponent& a_followComp,
				const Component::CameraFovResponseComponent& a_fovResponse,
				Component::TPSCameraStateComponent& a_stat,
				Component::CameraParamComponent& a_camParam
			)
			{
				if (!a_stat.isInitialized) return;

				// 追従していないフレームは速さも更新されないので、画角も止める
				const Engine::ECS::Entity _target = a_followComp.target;
				if (!a_ctx.pWorld->HasComponent<Component::LocalTransformComponent>(_target)) return;
				if (!a_ctx.pWorld->HasComponent<Component::LookAngleComponent>(_target)) return;
				if (!a_ctx.pWorld->HasComponent<Component::CameraFocusTargetComponent>(_target)) return;

				UpdateFov(a_fovResponse, a_stat, a_camParam, a_ctx.dt);
			}
		)
		// 絞り込みに使わない読み : 追従先の有無の確認
		.Reads<Component::LocalTransformComponent, Component::LookAngleComponent, Component::CameraFocusTargetComponent>()
		// 順序 : TPSCameraFollowSystem がなました速さを使う
		.After("TPSCameraFollowSystem");
	}
}
