#include "SceneSettingsPanel.h"

#include "Engine/Scene/SceneManager/SceneManager.h"
#include "Engine/Scene/BaseScene/BaseScene.h"
#include "Engine/ECS/World/World.h"
#include "Engine/Resource/Manager/AssetDatabase/AssetDatabase.h"
#include "Editor/Panel/BuildPanel/BuildPackage/AssetCollector/AssetCollector.h"

namespace Editor
{
	void SceneSettingsPanel::OnDrawImGui(EditorContext& a_editContext)
	{
		auto* _pSceneManager = a_editContext.pServices ? a_editContext.pServices->pSceneManager : nullptr;

		Engine::Scene::BaseScene* _pScene = _pSceneManager ? _pSceneManager->RefCurrentTopScene() : nullptr;
		if (!_pScene)
		{
			Engine::EditorField::HelpText("No scene");
			return;
		}

		Engine::EditorField::Value("Scene", "%s", GetSceneName(a_editContext, _pScene).c_str());
		Engine::EditorField::HelpText("シーンを保存すると一緒に保存されます");
		Engine::EditorField::Line();

		if (!ImGui::BeginTabBar("SceneSettingsTabs")) return;

		if (ImGui::BeginTabItem("Ambient"))
		{
			DrawAmbientTab(a_editContext, _pScene);
			ImGui::EndTabItem();
		}

		//------------------------------------------------------------------
		// シーンの音量
		//
		// 環境設定と違い、重ねたシーンでも下のものは使われない。
		// 音はそれぞれ鳴らしたシーンの音量で鳴る
		//------------------------------------------------------------------
		if (ImGui::BeginTabItem("Sound"))
		{
			_pScene->RefAudio().DrawEdit();
			ImGui::EndTabItem();
		}

		//------------------------------------------------------------------
		// シーンの物理の設定(重力)
		//
		// 物理空間はシーンのワールドごとにあるので、重ねたシーンでも下のものは使われない
		//------------------------------------------------------------------
		if (ImGui::BeginTabItem("Physics"))
		{
			_pScene->RefPhysics().DrawEdit();
			ImGui::EndTabItem();
		}

		if (ImGui::BeginTabItem("Resources"))
		{
			DrawResourcesTab(_pScene);
			ImGui::EndTabItem();
		}

		if (ImGui::BeginTabItem("Preload"))
		{
			DrawPreloadTab(a_editContext, _pScene);
			ImGui::EndTabItem();
		}

		ImGui::EndTabBar();
	}

	std::string SceneSettingsPanel::GetSceneName(const EditorContext& a_editContext, const Engine::Scene::BaseScene* a_pScene) const
	{
		if (!a_editContext.pServices->pAssetDatabase) return a_pScene->GetGUID().String();

		const std::string _path = a_editContext.pServices->pAssetDatabase->GetFilePathFromGUID(a_pScene->GetGUID());
		return _path.empty() ? a_pScene->GetGUID().String() : Core::File::GetFileNameWithoutExtension(_path);
	}

	//======================================================================================
	// 環境設定
	//
	// 重ねたシーン(ポーズ画面など)が環境設定を切っていると、実際に絵へ出ているのは
	// その下のシーンのものなので、どのシーンのものが使われているかも出しておく。
	//======================================================================================
	void SceneSettingsPanel::DrawAmbientTab(EditorContext& a_editContext, Engine::Scene::BaseScene* a_pScene)
	{
		const Engine::Scene::BaseScene* _pSource = a_editContext.pServices->pSceneManager->RefAmbientSourceScene();
		if (_pSource != a_pScene)
		{
			if (_pSource)
			{
				Engine::EditorField::Value("In Use", "%s", GetSceneName(a_editContext, _pSource).c_str());
				Engine::EditorField::Tooltip("このシーンは環境設定を切っているので、下のシーンのものが使われています");
			}
			else
			{
				Engine::EditorField::WarningText("環境設定を使うシーンがありません(環境光・フォグ・空・平行光なし)");
			}
			Engine::EditorField::Line();
		}

		a_pScene->RefAmbient().DrawEdit(*a_editContext.pServices);
	}

	//======================================================================================
	// ワールドのリソース
	//
	// 何を出すかは ResourceMetaRegistry が持っているので、ここは型を知らずに並べるだけ
	//======================================================================================
	void SceneSettingsPanel::DrawResourcesTab(Engine::Scene::BaseScene* a_pScene)
	{
		Engine::ECS::World* _pWorld = a_pScene->RefWorld();
		if (!_pWorld) return;

		bool _isDrawn = false;
		for (const Engine::ECS::ResourceMeta& _meta : _pWorld->GetResourceRegistry().GetAll())
		{
			void* _pData = _pWorld->NRefResource(_meta.typeID);
			if (!_meta.func.edit || !_pData) continue;

			Engine::EditorField::Header(_meta.name.c_str());

			ImGui::PushID(_meta.name.c_str());
			Engine::ECS::ResourceEditContext _context = {};
			_context.pData = _pData;
			_context.pWorld = _pWorld;
			_meta.func.edit(_context);
			ImGui::PopID();

			_isDrawn = true;
		}

		if (!_isDrawn) Engine::EditorField::HelpText("(編集できるリソースはありません)");
	}

	//======================================================================================
	// 先読みの設定
	//
	// 計測は開くときに始まるので、フラグを立てただけでは今開いているシーンは計測されない。
	// 計測中かどうかは SceneManager が知っているので、そちらに聞いて出す。
	//======================================================================================
	void SceneSettingsPanel::DrawPreloadTab(EditorContext& a_editContext, Engine::Scene::BaseScene* a_pScene)
	{
		DrawPreloadCollect(a_editContext, a_pScene);
		DrawPreloadMisses(a_editContext, a_pScene);

		if (!m_preloadMessage.empty())
		{
			Engine::EditorField::HelpText("%s", m_preloadMessage.c_str());
		}

		const bool _isRecording = (a_editContext.pServices->pSceneManager->GetPreLoadRecordingScene() == a_pScene);
		a_pScene->RefConfig().DrawEdit(*a_editContext.pServices, _isRecording);
	}

	//======================================================================================
	// シーンファイルから集める
	//
	// ビルドのアセット集め(Build::AssetCollector)と同じ辿り方で、起点をこのシーンにしたもの。
	// 読むのは保存してあるシーンファイルなので、保存していない変更は入らない。
	// 今の一覧は消さずに足す(計測や先読み漏れで足したものを残すため)
	//======================================================================================
	void SceneSettingsPanel::DrawPreloadCollect(EditorContext& a_editContext, Engine::Scene::BaseScene* a_pScene)
	{
		Engine::EditorField::Header("Collect");

		const auto* _pAssetDatabase = a_editContext.pServices->pAssetDatabase;
		if (!_pAssetDatabase) return;

		if (ImGui::Button("Collect From Scene File"))
		{
			Build::AssetCollector _collector;
			const std::vector<Core::GUID> _guidVec = _collector.CollectSceneReferences(*_pAssetDatabase, a_pScene->GetGUID());
			const size_t _addCount = a_pScene->RefConfig().AddPreLoadAssetGUIDs(_guidVec);

			char _buf[256] = {};
			std::snprintf(_buf, sizeof(_buf), "シーンファイルから %zu 件見つけ、%zu 件を足しました(シーンを保存すると残ります)",
				_guidVec.size(), _addCount);
			m_preloadMessage = _buf;
		}
		Engine::EditorField::Tooltip(
			"保存してあるシーンファイルの中の GUID とパスを辿り、プレハブ・モデル・エフェクトなどを一覧へ足します。\n"
			"別のシーン(遷移先)には入りません。コードに直書きされたものや、実行時に決まるもの(出撃構成の武器など)は\n"
			"拾えないので、計測か下の先読み漏れで補ってください");
	}

	//======================================================================================
	// 先読み漏れ
	//
	// 記録は SceneManager が起動から終了まで持つ(別のシーンへ移っても消えない)。
	// 一覧へ足したら記録は忘れる
	//======================================================================================
	void SceneSettingsPanel::DrawPreloadMisses(EditorContext& a_editContext, Engine::Scene::BaseScene* a_pScene)
	{
		auto* _pSceneManager = a_editContext.pServices->pSceneManager;
		const std::vector<Core::GUID> _missVec = _pSceneManager->GetPreLoadMisses(a_pScene->GetGUID());

		Engine::EditorField::Header("Missed");
		Engine::EditorField::Value("Count", "%zu", _missVec.size());
		Engine::EditorField::Tooltip(
			"このシーンが動いている間に、まだ読まれていなかったために、その場で読んだもの。\n"
			"その場で読むのでフレームが止まりやすく、先読み一覧へ足しておくと開くときに読まれます");

		if (_missVec.empty())
		{
			Engine::EditorField::HelpText("(なし)");
			return;
		}

		if (ImGui::Button("Add Missed To List"))
		{
			const size_t _addCount = a_pScene->RefConfig().AddPreLoadAssetGUIDs(_missVec);
			_pSceneManager->ClearPreLoadMisses(a_pScene->GetGUID());

			char _buf[256] = {};
			std::snprintf(_buf, sizeof(_buf), "先読み漏れ %zu 件を足しました(シーンを保存すると残ります)", _addCount);
			m_preloadMessage = _buf;
			return;
		}
		Engine::EditorField::SameLine();
		if (Engine::EditorField::DeleteSmallButton("Clear Missed"))
		{
			_pSceneManager->ClearPreLoadMisses(a_pScene->GetGUID());
			return;
		}

		// FindAssetProperty は見つからなくてもログを出さない(const が無いので const を付けない)
		auto* _pAssetDatabase = a_editContext.pServices->pAssetDatabase;
		for (const auto& _guid : _missVec)
		{
			const Engine::Resource::AssetProperty* _pProp = _pAssetDatabase ? _pAssetDatabase->FindAssetProperty(_guid) : nullptr;
			if (_pProp)
			{
				Engine::EditorField::Text("[%s] %s", Engine::Resource::GetAssetTypeName(_pProp->type), _pProp->fileName.c_str());
			}
			else
			{
				Engine::EditorField::Text("%s", _guid.String().c_str());
			}
		}
	}
}
