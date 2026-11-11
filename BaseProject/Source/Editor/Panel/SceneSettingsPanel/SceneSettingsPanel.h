#pragma once
#include "Editor/Panel/IPanel.h"
#include "Editor/EditorCommon.h"

namespace Engine::Scene
{
	class BaseScene;
}

namespace Editor
{
	//======================================================================================
	// SceneSettingsPanel
	//
	// 今のシーン(一番上)の持ち物をまとめて触るパネル。どれもシーンと一緒に保存する。
	//
	//   Ambient : 環境設定(Engine::Scene::SceneAmbient)。環境光・平行光・影・フォグ・
	//             ボリュメトリックフォグ・空。パスやオブジェクトではなくここから編集する
	//   Sound   : シーンの音量(Engine::Scene::SceneAudio)
	//   Physics : 物理の設定(Engine::Scene::ScenePhysics。重力)
	//   Resources : ワールドのリソースのうち、ResourceTraits::Edit を書いて登録されたもの
	//   Preload : 設定(Engine::Scene::SceneConfig)。先読み一覧の確認・手直しと、
	//             次に開いたときに一覧を計測し直すフラグ(ファイルはシーンと別)。
	//             シーンファイルから辿って集める(Build::AssetCollector)のと、
	//             動いている間の先読み漏れ(SceneManager の記録)を一覧へ足すのもここ
	//
	// 以前は環境設定と設定が別のパネルで、どちらも「どのシーンか」を出すだけの
	// 同じ頭を持っていたので1つにした
	//======================================================================================
	class SceneSettingsPanel : public IPanel
	{
	public:
		~SceneSettingsPanel() override = default;

		const char* GetName() const override { return "Scene Settings"; }
		EPanelDock GetDefaultDock() const override { return EPanelDock::RightBottom; }
		void OnDrawImGui(EditorContext& a_editContext) override;

	private:

		// シーンの名前 : GUID からファイルを引いて出す(ファイルが無ければ GUID)
		std::string GetSceneName(const EditorContext& a_editContext, const Engine::Scene::BaseScene* a_pScene) const;

		// タブの中身
		void DrawAmbientTab(EditorContext& a_editContext, Engine::Scene::BaseScene* a_pScene);
		void DrawPreloadTab(EditorContext& a_editContext, Engine::Scene::BaseScene* a_pScene);

		/// <summary>
		/// 登録されたワールドのリソースの編集欄を並べる
		/// </summary>
		/// <param name="a_pScene">今のシーン</param>
		void DrawResourcesTab(Engine::Scene::BaseScene* a_pScene);

		/// <summary>
		/// シーンファイルの中身から参照を辿って先読み一覧へ足すボタン
		/// </summary>
		/// <param name="a_editContext">エディターの文脈</param>
		/// <param name="a_pScene">今のシーン</param>
		void DrawPreloadCollect(EditorContext& a_editContext, Engine::Scene::BaseScene* a_pScene);

		/// <summary>
		/// 動いている間に読まれた、一覧に無いもの(先読み漏れ)の一覧と、一覧へ足すボタン
		/// </summary>
		/// <param name="a_editContext">エディターの文脈</param>
		/// <param name="a_pScene">今のシーン</param>
		void DrawPreloadMisses(EditorContext& a_editContext, Engine::Scene::BaseScene* a_pScene);

	private:

		std::string m_preloadMessage = {};		// 最後に一覧へ足したときの結果(Preload タブに出す)
	};
}
