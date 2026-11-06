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
	class EffectAsset;

	namespace EffectAssetIO
	{
		/// <summary>
		/// 読み込み(参照アセットは EffectAsset::ResolveReferences で引く)
		/// </summary>
		/// <param name="a_path">ファイルパス(拡張子は無視する)</param>
		/// <returns>読んだエフェクト</returns>
		EffectAsset Read(const std::string& a_path);

		/// <summary>
		/// 書き出し
		/// </summary>
		/// <param name="a_path">ファイルパス(拡張子は無視する)</param>
		/// <param name="a_effect">書くエフェクト</param>
		void Write(const std::string& a_path, EffectAsset& a_effect);

		/// <summary>
		/// 作成 : 空のファイルを書き出す(メタファイルは AssetDatabase の監視が作る)
		/// </summary>
		/// <param name="a_assetDB">同名のものが無いかを見る先</param>
		/// <param name="a_path">Asset/Effect/ 以下のディレクトリ名</param>
		/// <param name="a_name">ファイルとエフェクトの名前</param>
		void Create(AssetDatabase& a_assetDB, const std::string& a_path, const std::string& a_name);
	}
}
