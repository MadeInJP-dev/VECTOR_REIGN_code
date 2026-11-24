#include "Application/App.h"
#include "Engine/MainEngine.h"
#include "Editor/Editor.h"

//==========================================================================================
// エントリポイント(組み立ての場所)
//
// 依存の向きは Editor → App → Engine → Core。どの層も上の層を知らないので、
// 全部を知っているこのファイルだけが部品をつなぐ。
// エディターはここで開発ツールの窓口(Engine::DevTool::IDevTool)としてエンジンへ差し込む。
// 差し込まなければ、エンジンとゲームはエディター無しで動く
//==========================================================================================

// アプリケーションのエントリポイント
int WINAPI WinMain(HINSTANCE /*a_hInstance*/, HINSTANCE /*a_hPrevInstance*/, LPSTR /*a_lpCmdLine*/, int /*a_nCmdShow*/)
{
	// 開発ツール(エディター)の差し込み : MainEngine::Init より前に済ませる。
	// 持ち主はここ。アプリ(エンジンの Release まで含む)より長く生きるよう先に作る
	auto _upEditor = std::make_unique<Editor::MainEditor>();
	Engine::MainEngine::Instance().SetDevTool(_upEditor.get());

	{
		App::Application _app = {};
		_app.Execute();
	}

	// エンジンは静的な寿命なので、壊れるエディターを指したまま残さない
	Engine::MainEngine::Instance().SetDevTool(nullptr);
	return 0;
}