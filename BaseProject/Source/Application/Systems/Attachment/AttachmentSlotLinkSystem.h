#pragma once

namespace Engine::ECS { class World; }

namespace App::System
{
	/// <summary>
	/// AttachmentSlotsComponent の各スロットが保存している GUID から、
	/// ランタイムの Entity(id) を解決する。
	/// (HierarchyComponent の parentGUID -&gt; parentID 解決と同じ流儀)
	/// </summary>
	class AttachmentSlotLinkSystem
	{
	public:

		static void Init(Engine::ECS::World& a_world);
	};
}
