#include "SceneManager.h"

#include "Engine/Scene/BaseScene/BaseScene.h"
#include "Engine/ECS/World/World.h"	// unique_ptr<World> を扱うので完全型が要る

#include "Engine/MainEngine.h"
#include "Engine/Graphics/GraphicsEngine.h"

#include "Engine/Resource/Manager/AssetDatabase/AssetDatabase.h"
#include "Engine/Resource/Manager/ResourceManager/ResourceManager.h"

#include "Engine/Audio/AudioManager.h"
#include "Engine/EngineServices.h"	// EngineServices
#include "Engine/Graphics/Frame/DrawSubmitter/DrawSubmitter.h"
#include "Engine/Graphics/Particle/ParticleBufferManager.h"
#include "Engine/Resource/Data/Texture/IO/TextureIO.h"

#include "Engine/DevTool/IDevTool.h"
#include "Engine/Time/HangWatchdog/HangWatchdog.h"

//==========================================================================================
// SceneManager の先読みの記録 : シーンが使ったアセットを集め、先読みの漏れを見張る
//==========================================================================================
namespace Engine::Scene
{
	//======================================================================================
	// 先読み一覧の計測
	//======================================================================================
	void SceneManager::BeginRecordPreLoadAssets(Resource::ResourceManager& a_resourceManager, BaseScene& a_scene)
	{
		m_pPreLoadRecordingScene = &a_scene;
		a_resourceManager.BeginRecordRequests();

		ENGINE_LOG("[Scene] 先読み一覧の計測を始めます(シーンを閉じるまで)");
	}

	void SceneManager::EndRecordPreLoadAssets(Resource::ResourceManager& a_resourceManager)
	{
		BaseScene* _pScene = m_pPreLoadRecordingScene;
		m_pPreLoadRecordingScene = nullptr;
		if (!_pScene) return;

		std::vector<Core::GUID> _guidVec = a_resourceManager.EndRecordRequests();

		// データベースに無いもの(消えたファイルなど)は先読みしても読めないので外す
		auto& _assetDB = a_resourceManager.RefAssetDatabase();
		std::erase_if(_guidVec, [&_assetDB](const Core::GUID& a_guid) { return !_assetDB.IsValid(a_guid); });

		//------------------------------------------------------------------
		// 一覧へ足し込んで、フラグを下ろす
		//
		// 置き換えないのは、1回のプレイでは通らない流れ(後半のウェーブ・死亡演出など)の
		// ものを前の計測から残すため。要らなくなったものは Preload タブで消す。
		//
		// 書くのは設定ファイルだけ。シーンファイルには触らない
		// (閉じるときのシーンの中身はプレイで動いた後のものなので)
		//------------------------------------------------------------------
		auto& _config = _pScene->RefConfig();
		const size_t _addCount = _config.AddPreLoadAssetGUIDs(_guidVec);
		_config.SetRecordPreLoadAssets(false);

		// 計測で拾ったものはもう漏れではない
		ClearPreLoadMisses(_pScene->GetGUID());

		const std::string _path = _assetDB.GetFilePathFromGUID(_pScene->GetGUID());
		if (_path.empty())
		{
			ENGINE_WARNING("[Scene] シーンファイルが見つからないため、計測した先読み一覧を保存できません : %s",
				_pScene->GetGUID().String().c_str());
			return;
		}

		_config.SaveFile(Core::File::GetDirFromPath(_path), Core::File::GetFileNameWithoutExtension(_path));

		ENGINE_LOG("[Scene] 先読み一覧を計測しました : %s (計測 %zu 件 / 新しく足した %zu 件 / 一覧 %zu 件)",
			_path.c_str(), _guidVec.size(), _addCount, _config.GetPreLoadAssetGUIDs().size());
	}

	void SceneManager::RecordUsedAsset(const Core::GUID& a_guid)
	{
		if (!m_isRecordUsedAssets || !a_guid.IsValid()) return;

		std::lock_guard _lock(m_usedAssetMutex);
		if (m_usedAssetGUIDSet.insert(a_guid).second)
		{
			m_usedAssetGUIDVec.push_back(a_guid);
		}
	}

	std::vector<Core::GUID> SceneManager::GetUsedAssetGUIDs() const
	{
		std::lock_guard _lock(m_usedAssetMutex);
		return m_usedAssetGUIDVec;
	}

	//======================================================================================
	// 先読み漏れの記録
	//
	// 読み込み済みのシーン(ロード画面が出ていない間)の場だけを載せる。
	// シーンを積んだばかり・外したばかりの間は載せないので、組み立ての読み込みは数えない。
	// 場の番号は使い回されるので、毎フレーム外してから載せ直す
	//======================================================================================
	void SceneManager::UpdatePreLoadMissWatch(bool a_isWatch)
	{
		std::array<Core::GUID, Resource::MAX_LOAD_SCOPE_COUNT> _watchScenes = {};
		_watchScenes.fill(Core::DEFAULT_GUID);

		if (a_isWatch && !IsLoadingScreenVisible())
		{
			for (const auto& _upScene : m_upBaseSceneVec)
			{
				if (!_upScene->IsReady() || _upScene.get() == m_pPreLoadRecordingScene) continue;

				// エンジンの場は誰のものでもない(場を作れなかったシーン)
				const Resource::LoadScopeID _scope = _upScene->GetLoadScope();
				if (_scope == Resource::PERSISTENT_LOAD_SCOPE || _scope >= _watchScenes.size()) continue;

				_watchScenes[_scope] = _upScene->GetGUID();
			}
		}

		std::lock_guard _lock(m_preLoadMissMutex);
		m_preLoadMissWatchScenes = _watchScenes;
	}

	void SceneManager::RecordPreLoadMiss(const Core::GUID& a_guid, Resource::LoadScopeID a_loadScope)
	{
		if (!a_guid.IsValid() || a_loadScope >= Resource::MAX_LOAD_SCOPE_COUNT) return;

		Core::GUID _sceneGUID = Core::DEFAULT_GUID;
		{
			std::lock_guard _lock(m_preLoadMissMutex);
			_sceneGUID = m_preLoadMissWatchScenes[a_loadScope];
			if (!_sceneGUID.IsValid()) return;

			auto& _record = m_preLoadMissMap[_sceneGUID];
			if (!_record.guidSet.insert(a_guid).second) return;
			_record.guidVec.push_back(a_guid);
		}

		// 初めて漏れたときだけ出す。パスはデータベースの写しから引く(値で返すのでどのスレッドからでもよい)
		std::string _path = a_guid.String();
		if (auto* _pResourceManager = m_pEngine ? m_pEngine->RefResourceManager() : nullptr)
		{
			const std::string _filePath = _pResourceManager->RefAssetDatabase().GetFilePathFromGUID(a_guid);
			if (!_filePath.empty()) _path = _filePath;
		}
		ENGINE_WARNING("[Scene] 先読み漏れ : %s (Scene Settings の Preload タブで一覧へ足せます)", _path.c_str());
	}

	std::vector<Core::GUID> SceneManager::GetPreLoadMisses(const Core::GUID& a_sceneGUID) const
	{
		std::lock_guard _lock(m_preLoadMissMutex);
		const auto _it = m_preLoadMissMap.find(a_sceneGUID);
		return (_it != m_preLoadMissMap.end()) ? _it->second.guidVec : std::vector<Core::GUID>{};
	}

	void SceneManager::ClearPreLoadMisses(const Core::GUID& a_sceneGUID)
	{
		std::lock_guard _lock(m_preLoadMissMutex);
		m_preLoadMissMap.erase(a_sceneGUID);
	}
}
