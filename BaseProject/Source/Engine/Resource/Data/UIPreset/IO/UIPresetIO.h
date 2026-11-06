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
	struct UIPreset;

	namespace UIPresetIO
	{
		// 置き場
		inline constexpr const char* ASSET_DIR = "Asset/UIPreset/";

		/// <summary>
		/// 読み込み
		/// </summary>
		/// <param name="a_path">ファイルパス(拡張子は無視する)</param>
		/// <returns>読んだプリセット</returns>
		UIPreset Read(const std::string& a_path);

		/// <summary>
		/// 書き出し : 書いたら「書き戻しが要る」の印(isDirty)を下ろす
		/// </summary>
		/// <param name="a_path">ファイルパス(拡張子は無視する)</param>
		/// <param name="a_preset">書くプリセット</param>
		void Write(const std::string& a_path, UIPreset& a_preset);

		/// <summary>
		/// 作成 : メタファイルを先に作って GUID を発行し、既定の中身で書き出す
		/// </summary>
		/// <param name="a_assetDB">GUID を発行する先</param>
		/// <param name="a_path">Asset/UIPreset/ 以下のディレクトリ名(空なら直下)</param>
		/// <param name="a_name">ファイルとプリセットの名前</param>
		/// <param name="a_decorationJson">飾りの中身(空なら既定)</param>
		/// <returns>発行した GUID(すでにあればその GUID)</returns>
		Core::GUID Create(
			AssetDatabase& a_assetDB,
			const std::string& a_path,
			const std::string& a_name,
			const std::string& a_decorationJson = "");
	}
}
