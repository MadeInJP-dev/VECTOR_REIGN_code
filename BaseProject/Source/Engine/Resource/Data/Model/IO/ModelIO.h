#pragma once
//==========================================================================================
//
// ModelIO
//
// モデルの読み書き。モデルはメッシュ・アニメーション・取り込んだマテリアルを中に持つ
// (サブアセットの独立したファイルとメタは作らない)。
//
//   .obmdl : 全部入り(バイナリ)。読むのはこちらだけ
//   .ojmdl : 中身の目録(JSON)。メッシュとアニメーションのキーは省く。人が読むためと、
//            提出用パッケージの収集(AssetCollector)がテクスチャの GUID を拾うためのもの
//   .gltf  : 書き出す前の元データ。.obmdl が無ければこちらを直接読む
//
// 外から中身を指すときは「モデルの中の番号」(ModelAssetData::materialIDs / animationIDs)を使う。
//
//==========================================================================================
namespace Engine::Resource
{
	class Model;
	class ResourceManager;

	namespace ModelIO
	{
		/// <summary>
		/// モデルの読み込み(.obmdl があればそれ、無ければ .gltf)
		/// </summary>
		/// <param name="a_filePath">モデルファイルパス</param>
		/// <param name="a_ctx">ビルドコンテキスト。GPU のバッチが無ければモデル1体分をここで開く</param>
		/// <returns>読んだモデル(読めなければ空)</returns>
		Model Read(const std::string& a_filePath, const ResourceBuildContext& a_ctx);

		/// <summary>
		/// 読み込み済みのモデルを .obmdl(全部入り)と .ojmdl(目録)へ書き出す
		/// </summary>
		/// <param name="a_filePath">書き出すパス(拡張子は無視する)</param>
		/// <param name="a_model">書くモデル</param>
		/// <param name="a_resourceManager">中身(メッシュ・マテリアル・アニメーション)の実体を引く先</param>
		/// <returns>中身を全部引けて書けたら true</returns>
		bool Write(const std::string& a_filePath, const Model& a_model, ResourceManager& a_resourceManager);
	}
}
