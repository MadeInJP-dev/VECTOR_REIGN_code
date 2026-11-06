#pragma once
//==========================================================================================
// ファイルの読み書きは IO の関数だけが受け持つ(データ型にはファイルを触る処理を置かない)。
//   Read  : ファイル → データ(テクスチャは GUID まで。引くのは Material::ResolveReferences)
//   Write : データ → ファイル(.ojmtrl と .obmtrl の両方)
//==========================================================================================
namespace Engine::Resource
{
	struct Material;

	namespace MaterialIO
	{
		/// <summary>
		/// 読み込み
		/// </summary>
		/// <param name="a_path">ファイルパス(拡張子は無視する)</param>
		/// <returns>読んだマテリアル</returns>
		Material Read(const std::string& a_path);

		/// <summary>
		/// 書き出し
		/// </summary>
		/// <param name="a_path">ファイルパス(拡張子は無視する)</param>
		/// <param name="a_material">書くマテリアル</param>
		void Write(const std::string& a_path, Material& a_material);
	}
}
