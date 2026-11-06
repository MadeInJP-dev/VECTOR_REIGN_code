#include "FontIO.h"

namespace Engine::Resource::FontIO
{
	Font Read(const std::string& a_filePath)
	{
		Font _font = {};

		// ファイルを丸ごと読む
		std::ifstream _file(a_filePath, std::ios::binary);
		if (!_file.is_open())
		{
			ENGINE_WARNING("[Font] フォントファイルを開けません : %s", a_filePath.c_str());
			return _font;
		}

		_file.seekg(0, std::ios::end);
		const std::streamsize _fileSize = _file.tellg();
		_file.seekg(0, std::ios::beg);
		if (_fileSize <= 0)
		{
			ENGINE_WARNING("[Font] フォントファイルが空です : %s", a_filePath.c_str());
			return _font;
		}

		std::vector<uint8_t> _fontData(static_cast<size_t>(_fileSize));
		if (!_file.read(reinterpret_cast<char*>(_fontData.data()), _fileSize))
		{
			ENGINE_WARNING("[Font] フォントファイルの読み込みに失敗しました : %s", a_filePath.c_str());
			return _font;
		}

		// 読めなかったときは空のまま返す。使う側は Font::IsValid() を見て描画を諦める
		_font.InitFromData(std::move(_fontData), a_filePath);
		return _font;
	}
}
