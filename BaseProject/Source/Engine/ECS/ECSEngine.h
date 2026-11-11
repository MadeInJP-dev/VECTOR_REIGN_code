#pragma once

namespace Engine { struct EngineServices; }

namespace Engine::ECS
{
	class World;
	class ComponentMetaRegistry;
	class ResourceMetaRegistry;

	//==========================================================================================
	// ゲーム側が ECS へ渡すもの
	//==========================================================================================
	struct GameModule
	{
		void (*registerComponents)(ComponentMetaRegistry&) = nullptr;	// コンポーネントの登録(プロセスで1回)
		void (*registerResources)(ResourceMetaRegistry&) = nullptr;		// 保存と編集の対象にするリソースの登録(プロセスで1回)
		void (*registerSystems)(World&) = nullptr;						// システムの登録(ワールドごと)
		std::function<void(World&)> setupWorld = nullptr;				// ゲーム用のリソースを置く(ワールドごと)
	};

	//==========================================================================================
	// ECS の「アプリで1つ」のもの
	//
	// 持ち主は MainEngine。シーンごとのワールドはここから作る
	// (Jolt の PhysicsEngine と PhysicsWorld の関係と同じ)。
	//
	// 型情報をプロセスに1つだけ持つので、同じ型はどのワールドでも同じタイプIDになる。
	// すべてのワールドが消えてから壊すこと
	//==========================================================================================
	class ECSEngine
	{
	public:

		ECSEngine();
		~ECSEngine();

		NON_COPYABLE_NON_MOVABLE(ECSEngine);

		/// <summary>
		/// ゲーム側の登録の入口を受け取り、コンポーネントを登録する。起動時に1度だけ呼ぶ
		/// </summary>
		void SetGameModule(GameModule a_module);

		/// <summary>
		/// ワールドを作る。ゲーム側のシステムとリソースはまだ入っていない
		/// </summary>
		/// <param name="a_services">システムへ渡すアプリ寿命のサービス</param>
		std::unique_ptr<World> CreateWorld(const EngineServices& a_services);

		/// <summary>
		/// ゲーム側のシステムとリソースをワールドへ入れる
		/// </summary>
		void InstallGameModule(World& a_world);

		// 型情報 : 基盤の確認など、ワールドを通さずに型を登録するときに使う
		ComponentMetaRegistry& RefComponentRegistry() { return *m_upRegistry; }

	private:

		friend class World;

		// ワールドが消えるときに呼ばれる
		void OnWorldDestroyed() { --m_liveWorldCount; }

		// エンジンが前提にしているコンポーネント(ライフサイクルのタグ・GUID・親子)を登録する
		void RegisterEngineComponents();

	private:

		std::unique_ptr<ComponentMetaRegistry> m_upRegistry;	// コンポーネントの型情報
		std::unique_ptr<ResourceMetaRegistry> m_upResourceRegistry;	// 保存と編集の対象にするリソース
		GameModule	m_gameModule = {};							// ゲーム側の登録の入口
		int			m_liveWorldCount = 0;						// 生きているワールドの数
	};
}
