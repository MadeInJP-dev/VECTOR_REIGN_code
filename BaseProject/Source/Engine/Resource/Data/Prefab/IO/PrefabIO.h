#pragma once
//==========================================================================================
//
// PrefabIO
//
// プレハブ(.ojprfb / .obprfb)の読み書き。
// コンポーネントの名前と大きさはワールドのメタ情報から引くので、読み書きともに World が要る。
//
//==========================================================================================
namespace Engine::ECS
{
	class World;
}

namespace Engine::Resource
{
	class AssetDatabase;
	class Prefab;
	struct ResourceBuildContext;

	namespace PrefabIO
	{
		// 置き場
		inline constexpr const char* ASSET_DIR = "Asset/Prefab/";

		/// <summary>
		/// 読み込み
		/// </summary>
		/// <remarks>ワールドが無いと中身を読めないので、知らせて空のプレハブを返す</remarks>
		/// <param name="a_path">ファイルパス(拡張子は無視する)</param>
		/// <param name="a_pWorld">コンポーネントの型を引くワールド</param>
		/// <returns>読んだプレハブ</returns>
		Prefab Read(const std::string& a_path, ECS::World* a_pWorld);

		/// <summary>
		/// 書き出し(.oj* と .ob* の両方)。置き場のフォルダが無ければ作る
		/// </summary>
		/// <remarks>ワールドが無いとコンポーネントを1つも書けず中身の消去になるので、書かない</remarks>
		/// <param name="a_path">ファイルパス(拡張子は無視する)</param>
		/// <param name="a_prefab">書くプレハブ</param>
		/// <param name="a_pWorld">コンポーネントの型を引くワールド</param>
		void Write(const std::string& a_path, Prefab& a_prefab, ECS::World* a_pWorld);

		/// <summary>
		/// 作成 : 空のプレハブを書き出す(メタファイルと GUID は AssetDatabase の監視が用意する)
		/// </summary>
		/// <param name="a_assetDB">同名がすでにあるかを調べる先</param>
		/// <param name="a_pWorld">コンポーネントの型を引くワールド</param>
		/// <param name="a_path">Asset/Prefab/ 以下のディレクトリ名</param>
		/// <param name="a_name">ファイルの名前</param>
		void Create(AssetDatabase& a_assetDB, ECS::World* a_pWorld, const std::string& a_path, const std::string& a_name);

		/// <summary>
		/// 読み込みに使うワールドを引く(読み込みの文脈が持つシーンマネージャーのワールド)
		/// </summary>
		/// <param name="a_pContext">読み込みの文脈</param>
		/// <returns>初期化済みのワールド(無ければ nullptr)</returns>
		ECS::World* FindWorld(const ResourceBuildContext* a_pContext);

		/// <summary>
		/// 書き出し先のフォルダを作る(Prefab と EffectPrefab の Write で使う)
		/// </summary>
		/// <param name="a_path">ファイルパス</param>
		void CreateDirectoryOf(const std::string& a_path);
	}
}
