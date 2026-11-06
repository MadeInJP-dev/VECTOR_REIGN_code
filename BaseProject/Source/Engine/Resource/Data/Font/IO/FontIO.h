#pragma once
//==========================================================================================
// フォントファイル(.ttf / .otf / .ttc)の読み込み。
//   Read : ファイルを読んで中身を解釈する(CPU だけ。アトラスは Font::Upload で作る)
// 変換しないので書き出しは無い
//==========================================================================================
namespace Engine::Resource
{
	class Font;

	namespace FontIO
	{
		/// <summary>
		/// フォントファイルを読む
		/// </summary>
		/// <param name="a_filePath">ファイルパス</param>
		/// <returns>読んだフォント(読めなければ空。使う側は Font::IsValid を見る)</returns>
		Font Read(const std::string& a_filePath);
	}
}
