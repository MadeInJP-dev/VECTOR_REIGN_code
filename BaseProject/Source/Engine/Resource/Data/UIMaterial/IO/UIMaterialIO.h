#pragma once
//==========================================================================================
// ファイルの読み書きは IO の関数だけが受け持つ(データ型にはファイルを触る処理を置かない)。
//   Read  : ファイル → データ(GUID まで。ハンドルの解決はしない)
//   Write : データ → ファイル(.oj* と .ob* の両方)
// 参照の解決(GUID → ハンドル)は読み込み側(ResourceManager)がデータの ResolveReferences で行う
//==========================================================================================
namespace Engine::Resource
{
	class AssetDatabase;
	struct UIMaterial;

	namespace UIMaterialIO
	{
		/// <summary>
		/// 読み込み(ノイズのテクスチャは UIMaterial::ResolveReferences で引く)
		/// </summary>
		/// <param name="a_path">ファイルパス(拡張子は無視する)</param>
		/// <returns>読んだマテリアル</returns>
		UIMaterial Read(const std::string& a_path);

		/// <summary>
		/// 書き出し
		/// </summary>
		/// <param name="a_path">ファイルパス(拡張子は無視する)</param>
		/// <param name="a_material">書くマテリアル</param>
		void Write(const std::string& a_path, UIMaterial& a_material);

		/// <summary>
		/// 作成 : 既定の設定でファイルを書き出す(メタファイルは AssetDatabase の監視が作る)
		/// </summary>
		/// <param name="a_assetDB">同名のものが無いかを見る先</param>
		/// <param name="a_path">Asset/UIMaterial/ 以下のディレクトリ名</param>
		/// <param name="a_name">ファイルとマテリアルの名前</param>
		void Create(AssetDatabase& a_assetDB, const std::string& a_path, const std::string& a_name);
	}
}
