#pragma once
//==========================================================================================
// ファイルの読み書きは IO の関数だけが受け持つ(データ型にはファイルを触る処理を置かない)。
//   Read  : ファイル → データ(GUID まで。ハンドルの解決はしない)
//   Write : データ → ファイル(.oj* と .ob* の両方)
// 参照の解決(GUID → ハンドル)は読み込み側(DefaultLoader)がデータの ResolveReferences で行う
//==========================================================================================
namespace Engine::Resource
{
	struct AnimationData;

	namespace AnimationIO
	{
		/// <summary>
		/// 読み込み
		/// </summary>
		/// <param name="a_path">ファイルパス(拡張子は無視する)</param>
		/// <returns>読んだアニメーション</returns>
		AnimationData Read(const std::string& a_path);

		/// <summary>
		/// 書き出し
		/// </summary>
		/// <param name="a_path">ファイルパス(拡張子は無視する)</param>
		/// <param name="a_animation">書くアニメーション</param>
		void Write(const std::string& a_path, AnimationData& a_animation);
	}
}
