#pragma once
//==========================================================================================
// ファイルの読み書きは IO の関数だけが受け持つ(データ型にはファイルを触る処理を置かない)。
//   Read  : ファイル → 頂点・面・サブセット(CPU だけ。GPU のデータは Mesh::Upload で作る)
//   Write : データ → ファイル(.ojmesh と .obmesh の両方)
//==========================================================================================
namespace Engine::Resource
{
	class Mesh;

	namespace MeshIO
	{
		/// <summary>
		/// 読み込み : GPU のデータはまだ作らない
		/// </summary>
		/// <param name="a_path">ファイルパス(拡張子は無視する)</param>
		/// <returns>読んだメッシュ</returns>
		Mesh Read(const std::string& a_path);

		/// <summary>
		/// 書き出し
		/// </summary>
		/// <param name="a_path">ファイルパス(拡張子は無視する)</param>
		/// <param name="a_mesh">書くメッシュ</param>
		void Write(const std::string& a_path, Mesh& a_mesh);
	}
}
