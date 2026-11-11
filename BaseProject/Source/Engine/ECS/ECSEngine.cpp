#include "ECSEngine.h"

#include "Engine/ECS/World/World.h"
#include "Engine/EditorField/EditorField.h"
#include "Engine/ECS/Components/GUIDComponent.h"
#include "Engine/ECS/Components/HierarchyComponent.h"

namespace Engine::ECS
{
	ECSEngine::ECSEngine()
		: m_upRegistry(std::make_unique<ComponentMetaRegistry>())
		, m_upResourceRegistry(std::make_unique<ResourceMetaRegistry>())
	{
		RegisterEngineComponents();
	}

	ECSEngine::~ECSEngine()
	{
		// ワールドの解放は型情報を引くので、残っていると順番が崩れている
		ENGINE_ERRLOG(m_liveWorldCount == 0, "ECSEngine より後までワールドが残っています(%d 個)", m_liveWorldCount);
	}

	//======================================================================================
	// エンジンが前提にしているコンポーネントの登録
	//--------------------------------------------------------------------------------------
	// 名前は保存データのキーなので変えない
	//======================================================================================
	void ECSEngine::RegisterEngineComponents()
	{
		m_upRegistry->RegisterType<PostDeserializeTag>("PostDeserializeTag");
		m_upRegistry->RegisterType<AwakeTag>("AwakeTag");
		m_upRegistry->RegisterType<StartTag>("StartTag");
		m_upRegistry->RegisterType<ActiveTag>("ActiveTag");
		m_upRegistry->RegisterType<ReleaseTag>("ReleaseTag");
		m_upRegistry->RegisterType<GUIDComponent>("GUIDComponent");
		m_upRegistry->RegisterType<HierarchyComponent>("HierarchyComponent");
	}

	void ECSEngine::SetGameModule(GameModule a_module)
	{
		m_gameModule = std::move(a_module);

		if (m_gameModule.registerComponents)
		{
			m_gameModule.registerComponents(*m_upRegistry);
		}

		if (m_gameModule.registerResources)
		{
			m_gameModule.registerResources(*m_upResourceRegistry);
		}
	}

	std::unique_ptr<World> ECSEngine::CreateWorld(const EngineServices& a_services)
	{
		++m_liveWorldCount;

		// World のコンストラクタは ECSEngine にだけ公開しているので make_unique は使えない
		return std::unique_ptr<World>(new World(this, m_upRegistry.get(), m_upResourceRegistry.get(), a_services));
	}

	void ECSEngine::InstallGameModule(World& a_world)
	{
		// 差し込みはアプリ起動時に一度きりなので、起動直後に気付ける
		ENGINE_ERRLOG(m_gameModule.registerSystems != nullptr, "ゲーム側の登録(GameModule)が渡されていません");

		if (m_gameModule.registerSystems) m_gameModule.registerSystems(a_world);
		if (m_gameModule.setupWorld) m_gameModule.setupWorld(a_world);
	}
}
