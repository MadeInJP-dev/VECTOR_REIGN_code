#pragma once
//==========================================================================================
//
// アーカイブ(.oj* / .ob*)の読み書きの共通部分
//
// どの種別の IO(XxxIO::Read / Write)も「パスからフォルダと名前を取り出して Archive を開き、
// データの Archive(ar) を通す」だけなので、それをここにまとめる。
// パスの拡張子は付いていてもいなくてもよい(Archive が .oj / .ob を付けて開く)
//
//==========================================================================================
namespace Engine::Resource::ArchiveIO
{
	/// <summary>
	/// パスのアーカイブを開いて a_func(Archive&) を呼ぶ
	/// </summary>
	/// <param name="a_mode">読むか書くか</param>
	/// <param name="a_path">ファイルのパス(拡張子は無視する)</param>
	/// <param name="a_ext">種別の拡張子の残り("mtrl" なら .ojmtrl / .obmtrl)</param>
	/// <param name="a_func">開いたアーカイブを受け取る処理</param>
	template<typename Func>
	void Open(Persistence::Archive::EMode a_mode, const std::string& a_path, const char* a_ext, Func&& a_func)
	{
		Persistence::Archive _ar(a_mode, Core::File::GetDirFromPath(a_path), Core::File::GetFileNameWithoutExtension(a_path), a_ext);
		a_func(_ar);
	}

	/// <summary>
	/// アーカイブからデータを読む : 空のデータを作って Archive(ar) を通す
	/// </summary>
	/// <param name="a_path">ファイルのパス(拡張子は無視する)</param>
	/// <param name="a_ext">種別の拡張子の残り</param>
	/// <returns>読んだデータ</returns>
	template<typename T>
	T Read(const std::string& a_path, const char* a_ext)
	{
		T _data = {};
		Open(Persistence::Archive::EMode::Load, a_path, a_ext, [&_data](Persistence::Archive& a_ar) { _data.Archive(a_ar); });
		return _data;
	}

	/// <summary>
	/// データをアーカイブへ書く(.oj* と .ob* の両方)
	/// </summary>
	/// <remarks>Archive(ar) は読み書きで同じ関数なので、データは const にできない</remarks>
	/// <param name="a_path">ファイルのパス(拡張子は無視する)</param>
	/// <param name="a_ext">種別の拡張子の残り</param>
	/// <param name="a_data">書くデータ</param>
	template<typename T>
	void Write(const std::string& a_path, const char* a_ext, T& a_data)
	{
		Open(Persistence::Archive::EMode::Save, a_path, a_ext, [&a_data](Persistence::Archive& a_ar) { a_data.Archive(a_ar); });
	}
}
