#pragma once
//==========================================================================================
//
// EffectPrefabIO
//
// エフェクトプレハブ(.ojefprfb / .obefprfb)の読み書き。
// 中身はプレハブなので、PrefabIO と同じく読み書きともに World が要る。
//
//==========================================================================================
namespace Engine::ECS
{
	class World;
}

namespace Engine::Resource
{
	class AssetDatabase;
	class EffectPrefab;

	namespace EffectPrefabIO
	{
		// 置き場
		inline constexpr const char* ASSET_DIR = "Asset/EffectPrefab/";

		/// <summary>
		/// 読み込み
		/// </summary>
		/// <remarks>ワールドが無いと中身を読めないので、知らせて空のものを返す</remarks>
		/// <param name="a_path">ファイルパス(拡張子は無視する)</param>
		/// <param name="a_pWorld">コンポーネントの型を引くワールド</param>
		/// <returns>読んだエフェクトプレハブ</returns>
		EffectPrefab Read(const std::string& a_path, ECS::World* a_pWorld);

		/// <summary>
		/// 書き出し(.oj* と .ob* の両方)。置き場のフォルダが無ければ作る
		/// </summary>
		/// <remarks>ワールドが無いと中身の消去になるので、書かない</remarks>
		/// <param name="a_path">ファイルパス(拡張子は無視する)</param>
		/// <param name="a_effectPrefab">書くエフェクトプレハブ</param>
		/// <param name="a_pWorld">コンポーネントの型を引くワールド</param>
		void Write(const std::string& a_path, EffectPrefab& a_effectPrefab, ECS::World* a_pWorld);

		/// <summary>
		/// 作成 : 空のエフェクトプレハブを書き出す(メタファイルと GUID は AssetDatabase の監視が用意する)
		/// </summary>
		/// <param name="a_assetDB">同名がすでにあるかを調べる先</param>
		/// <param name="a_pWorld">コンポーネントの型を引くワールド</param>
		/// <param name="a_path">Asset/EffectPrefab/ 以下のディレクトリ名</param>
		/// <param name="a_name">ファイルの名前</param>
		void Create(AssetDatabase& a_assetDB, ECS::World* a_pWorld, const std::string& a_path, const std::string& a_name);
	}
}
