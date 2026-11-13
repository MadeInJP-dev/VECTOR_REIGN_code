#include "FollowAnimationNodeSystem.h"
#include "Engine/ECS/World/World.h"

#include "Application/Components/Transform/FollowAnimationNodeComponent.h"
#include "Engine/ECS/Components/HierarchyComponent.h"
#include "Application/Components/Animation/AnimatorComponent.h"

#include "Application/Components/Transform/LocalTransformComponent.h"

namespace App::System
{
	void FollowAnimationNodeSystem::Init(Engine::ECS::World& a_world)
	{
		a_world.ActiveTask<const Component::FollowAnimationNodeComponent, const Engine::ECS::HierarchyComponent, Component::LocalTransformComponent>(
			Engine::ECS::ESystemPhase::PostUpdate,
			"FollowAnimationNodeSystem",
			[]
			(
				Engine::ECS::Chunk* /*a_pChunk*/,
				uint32_t a_count,
				const Engine::ECS::SystemContext& a_ctx,
				const Component::FollowAnimationNodeComponent* a_followArray,
				const Engine::ECS::HierarchyComponent* a_hierarchyArray,
				Component::LocalTransformComponent* a_transArray
			)
			{
				for (size_t _i = 0; _i < a_count; ++_i)
				{
					const Component::FollowAnimationNodeComponent& _followComp = a_followArray[_i];
					const Engine::ECS::HierarchyComponent& _hierarchyComp = a_hierarchyArray[_i];
					Component::LocalTransformComponent& _trsComp = a_transArray[_i];

					// 親エンティティはヒエラルキーから取得する
					Engine::ECS::Entity _parentID = _hierarchyComp.parentID;
					if (_parentID == Engine::ECS::Limits::INVALID_ENTITY) continue;

					// 親のアニメーターが組んだノードのポーズ
					const auto* _pAnimComp = a_ctx.pWorld->RefData<Component::AnimatorComponent>(_parentID);
					if (!_pAnimComp) continue;

					const auto _nodePoseVec = Component::GetAnimatorNodePose(*a_ctx.pWorld, *_pAnimComp);
					if (_nodePoseVec.empty()) continue;
					if (_followComp.targetNodeIdx >= _nodePoseVec.size()) continue;

					// 対象ノードのローカル行列(親モデル空間)を取得。
					// 親エンティティのワールドは後段の CommitHierarchyWorldMatrixSystem が
					// world = local * parentWorld として掛けるため、ここでは掛けない。
					const Math::Matrix _nodeMat = _nodePoseVec[_followComp.targetNodeIdx].world;

					// ノード基準のオフセット行列(回転 → スケール → 平行移動)
					const Math::Matrix _offsetMat =
						Math::Matrix::CreateFromQuaternion(_followComp.offsetRotation) *
						Math::Matrix::CreateScale(_followComp.offsetScale) *
						Math::Matrix::CreateTranslation(_followComp.offsetPosition);

					// ノードのローカルに、ノード基準のオフセットを適用したローカル行列
					const Math::Matrix _finalLocalMat = _offsetMat * _nodeMat;

					// 行列から位置・回転・スケールを抽出して書き戻す
					_finalLocalMat.Decompose(_trsComp.scale, _trsComp.quat, _trsComp.pos);

					_trsComp.isDirty = true;
				}
			}
		)
		// 絞り込みに使わない読み : 親のアニメーターと、それが組んだノードのポーズ
		.Reads<Component::AnimatorComponent>()
		.ReadsResource<Engine::Pool::ItemPool<Engine::Graphics::Animation::AnimatorInstance>, Engine::Pool::RangePool<Engine::Resource::NodePoseMatrix>>();
	}
}
