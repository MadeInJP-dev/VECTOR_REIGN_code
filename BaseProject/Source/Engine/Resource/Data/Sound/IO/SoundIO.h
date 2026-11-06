#pragma once
//==========================================================================================
// サウンド(.wav)の読み込み。
// SoundEffect はオーディオエンジンがファイルを読んで作るので、読み込みと作成は分けられない
//==========================================================================================
namespace Engine::Resource
{
	class Sound;

	namespace SoundIO
	{
		/// <summary>
		/// サウンドを読む
		/// </summary>
		/// <param name="a_filePath">ファイルパス</param>
		/// <param name="a_pAudioEngine">SoundEffect を作る先。nullptr なら空のサウンドを返す</param>
		/// <returns>読んだサウンド</returns>
		Sound Read(const std::string& a_filePath, DirectX::AudioEngine* a_pAudioEngine);
	}
}
