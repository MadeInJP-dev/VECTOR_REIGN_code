#pragma once
namespace Engine::ECS
{
	class World;

	/// <summary>
	/// リソースの編集に渡す文脈
	/// </summary>
	struct ResourceEditContext
	{
		void* pData = nullptr;
		World* pWorld = nullptr;
	};

	/// <summary>
	/// リソースに対する処理の登録構造体
	///
	/// 必要なもののみ書く。書かなかったものは登録されず、呼ぶ側が飛ばす
	///   static void Archive(Engine::Persistence::Archive&amp; a_ar, void* a_pData);	// シーンと一緒に保存する
	///   static void Edit(ResourceEditContext&amp; a_context);							// エディターの Scene Settings に出す
	///
	/// 実際に効かせるには ResourceMetaRegistry への登録が要る(ゲーム側は GameModule::RegisterResources)
	/// </summary>
	/// <typeparam name="T">リソースの型</typeparam>
	template<typename T>
	struct ResourceTraits {};
}