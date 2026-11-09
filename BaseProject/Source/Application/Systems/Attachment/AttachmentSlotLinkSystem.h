#pragma once

#include "Engine/ECS/System/ISystem.h"

namespace App::System
{
	//==========================================================================================
	// AttachmentSlotLinkSystem
	//
	// AttachmentSlotsComponent の各スロットが保存している GUID から、
	// ランタイムの Entity(id) を解決する。
	// (HierarchyComponent の parentGUID -> parentID 解決と同じ流儀)
	//==========================================================================================
	class AttachmentSlotLinkSystem : public Engine::ECS::ISystem
	{
	public:

		void Init(Engine::ECS::World& a_world) override;
	};
}
