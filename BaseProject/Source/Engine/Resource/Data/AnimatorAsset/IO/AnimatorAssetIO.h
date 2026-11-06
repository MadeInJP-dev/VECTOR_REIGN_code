#pragma once
//==========================================================================================
// ファイルの読み書きは IO の関数だけが受け持つ(データ型にはファイルを触る処理を置かない)。
//   Read  : ファイル → データ(GUID まで。ハンドルの解決はしない)
//   Write : データ → ファイル(.oj* と .ob* の両方)
// 参照の解決(GUID → ハンドル)は読み込み側(ResourceManager)がデータの ResolveReferences で行う
//==========================================================================================
namespace Engine::Resource
{
	class ResourceManager;
	class AnimatorAsset;

	namespace AnimatorAssetIO
	{
		/// <summary>
		/// 読み込み(参照モデルとアニメは AnimatorAsset::ResolveReferences で引く)
		/// </summary>
		/// <param name="a_path">ファイルパス(拡張子は無視する)</param>
		/// <returns>読んだアニメーター</returns>
		AnimatorAsset Read(const std::string& a_path);

		/// <summary>
		/// 書き出し : 再生するアニメのハンドルから GUID を書き戻してから書く
		/// </summary>
		/// <remarks>
		/// ノードの座標は保存しない側(エディター)が、呼ぶ前にグラフへ書き戻しておくこと
		/// </remarks>
		/// <param name="a_path">ファイルパス(拡張子は無視する)</param>
		/// <param name="a_animator">書くアニメーター</param>
		/// <param name="a_resourceManager">参照モデルからアニメの GUID を引く先</param>
		void Write(const std::string& a_path, AnimatorAsset& a_animator, const ResourceManager& a_resourceManager);

		/// <summary>
		/// 作成 : 空のファイルを書き出す(メタファイルは AssetDatabase の監視が作る)
		/// </summary>
		/// <param name="a_resourceManager">同名のものが無いかを見る先</param>
		/// <param name="a_path">ディレクトリ名</param>
		/// <param name="a_name">ファイルとアニメーターの名前</param>
		void Create(ResourceManager& a_resourceManager, const std::string& a_path, const std::string& a_name);
	}
}
