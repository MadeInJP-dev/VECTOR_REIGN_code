#pragma once

namespace Engine { struct EngineServices; }

namespace Engine::Time
{
	/// <summary>フレームの刻みの設定(エンジン設定の "TimeConfig")。持ち主は TimeManager</summary>
	struct TimeConfig
	{
		// FPSの上限(制限なし / 垂直同期 / 上限FPS)。プレイヤーが選んだものがあればそちら(MainEngine::GetFPSRate)
		EFPSRate fpsRate = EFPSRate::FPS_60;

		// 設定画面・保存(ConfigRegistry から呼ばれる)
		void DrawEdit(const Engine::EngineServices& a_services);
		void Archive(Persistence::Archive& a_archive);
	};
}
