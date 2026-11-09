#pragma once
//==========================================================================================
//
// ゲーム固有の型登録
//
// ワールドが1つ立ち上がるたびに、そこへ「このゲームが使うコンポーネント / システム /
// シングルトンリソース」を登録する。
//
// 以前は GameManager::Init がラムダを作って
// Engine::Scene::SceneManager::SetWorldInitCallback へ差し込んでいたが、
//   ・エンジンのシーン管理がゲーム側の登録処理を持ち回る形になっていた
//   ・GameManager::Init が451行まで膨らんでいた
// ため、World::RegisterGameTypes から呼ばれる関数として分けている。
//
// 新しいコンポーネントやシステムを足したら、ここに1行足すこと。
//
//==========================================================================================

namespace Engine::ECS
{
	class World;
}

namespace App::ECS
{
	/// <summary>このゲームのコンポーネントを登録する</summary>
	void RegisterComponents(Engine::ECS::World& a_world);

	/// <summary>このゲームのシステムを登録する</summary>
	void RegisterSystems(Engine::ECS::World& a_world);

	/// <summary>このゲームのワールド寿命のリソースを置く</summary>
	void SetupWorldResources(Engine::ECS::World& a_world);

	/// <summary>このゲームが使う型をワールドへ登録する(上の3つを順に呼ぶ)</summary>
	void RegisterGameTypes(Engine::ECS::World& a_world);
}
