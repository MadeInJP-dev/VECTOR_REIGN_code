#pragma once
//==========================================================================================
//
// ゲーム側の登録の入口
//
// ECSEngine へ渡す登録の入口(GameManager が GameModule に詰めて渡す)。
//   RegisterComponents  : コンポーネント。プロセスで1回
//   RegisterResources   : 保存と編集の対象にするリソース。プロセスで1回
//   RegisterSystems     : システム。ワールドごと
//   SetupWorldResources : ワールド寿命のリソース。ワールドごと
//
// 新しいコンポーネントやシステムを足したら、ここに1行足すこと。
//
//==========================================================================================

namespace Engine::ECS
{
	class World;
	class ComponentMetaRegistry;
	class ResourceMetaRegistry;
}

namespace App::GameModule
{
	/// <summary>このゲームのコンポーネントを登録する</summary>
	void RegisterComponents(Engine::ECS::ComponentMetaRegistry& a_registry);

	/// <summary>シーンと一緒に保存し、エディターで触るリソースを登録する</summary>
	void RegisterResources(Engine::ECS::ResourceMetaRegistry& a_registry);

	/// <summary>このゲームのシステムを登録する</summary>
	void RegisterSystems(Engine::ECS::World& a_world);

	/// <summary>このゲームのワールド寿命のリソースを置く</summary>
	void SetupWorldResources(Engine::ECS::World& a_world);
}
