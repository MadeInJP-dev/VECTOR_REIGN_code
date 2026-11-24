#include "DeathEventClearSystem.h"

#include "Engine/ECS/World/World.h"

#include "Application/WorldResource/DeathEventResource.h"

namespace App::System
{
	//==============================================================================
	// DeathEventClearSystem
	//
	// 前のフレームに積まれた死亡イベントを捨てる。
	//
	// 読み手が複数(死亡エフェクト・スコア加算など)いるので、
	// HitEventResource と同じく「積む側・読む側・消す側」を分けている。
	// 先に読んだ方がクリアしてしまうと、後から登録されたシステムが
	// 登録順に振り回されて動いたり動かなかったりするため。
	//==============================================================================
	void DeathEventClearSystem::Init(Engine::ECS::World& a_world)
	{
		// コンポーネントを回さないのでカスタムタスクで登録する(フレームに1回だけ走る)
		a_world.CustomTask(
			Engine::ECS::ESystemPhase::PreUpdate,
			"DeathEventClearSystem",
			Engine::ECS::ReadList<>{},
			Engine::ECS::WriteList<>{},
			[](const Engine::ECS::SystemContext& a_ctx)
			{
				if (!a_ctx.pWorld) return;
				if (!a_ctx.pWorld->HasResource<WorldResource::DeathEventResource>()) return;

				a_ctx.pWorld->RefResource<WorldResource::DeathEventResource>().Clear();
			}
		)
		.WritesResource<WorldResource::DeathEventResource>();
	}
}
