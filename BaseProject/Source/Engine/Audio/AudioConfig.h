#pragma once

namespace Engine { struct EngineServices; }

namespace Engine::Audio
{
	//==========================================================================================
	// 音の出力の設定(エンジン設定の "AudioConfig")。持ち主は AudioManager
	//
	// 鳴る音量 = 鳴らす側 × シーン(SceneAudio) × プレイヤー(ユーザーデータ) × ここの出力音量。
	// シーンとプレイヤーの段は音同士のつり合いを決め、ここは全体の大きさだけを決める。
	// 他のソフトと並べたときに小さすぎないよう、既定で持ち上げてある(2026-11-13 のプレイ感想)。
	//
	// 持ち上げると、大きな音が重なったときに割れる。出力の手前にリミッターを置いて防ぐ。
	// リミッターはオーディオエンジンを作るときにしか付け外しできないので、反映は次の起動から
	//==========================================================================================
	struct AudioConfig
	{
		static constexpr float OUTPUT_GAIN_DB_MIN = -24.0f;
		static constexpr float OUTPUT_GAIN_DB_MAX = 24.0f;

		float outputGainDb = 17.0f;		// 出力全体に掛ける音量(dB)。0 で素通し
		bool isMasteringLimiter = true;	// 出力の手前で音を抑えて割れを防ぐか(反映は次の起動から)

		/// <summary>
		/// 出力音量を倍率で返す
		/// </summary>
		/// <returns>outputGainDb を範囲へ丸めてから倍率に直したもの</returns>
		float CalcOutputGainScale() const;

		/// <summary>
		/// 設定画面の欄を描く(ConfigRegistry から呼ばれる)
		/// </summary>
		/// <param name="a_services">エンジンのサービス(使わない)</param>
		void DrawEdit(const Engine::EngineServices& a_services);

		/// <summary>
		/// 保存・読み込み(ConfigRegistry から呼ばれる)
		/// </summary>
		/// <param name="a_archive">読み書き先</param>
		void Archive(Persistence::Archive& a_archive);
	};
}
