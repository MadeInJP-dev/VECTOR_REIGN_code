#pragma once
//==========================================================================================
//
// RenderingPipelineAssetIO
//
// パイプラインアセット(.ojrpipe)の読み書き。
// 他のアセット(EffectAssetIO など)と同じ形にしてあるが、
// 読み込みには PassMetaRegistry が要る点だけが違う。
//
// 保存されているのはパスの「型ID」と配線だけなので、
// 読むときにレジストリから実体を作り直す必要がある。
// レジストリは ResourceBuildContext 経由で渡ってくる(GraphicsEngine が持ち主)。
//
// 形式はJSON固定。
// バイナリは「書いた順にそのまま並べるだけ」でキーを持たないので、
// パスにパラメータを1つ足しただけで、それ以降の読み出しが全部ずれる。
// パスの種類ぶんだけ増改築が起きる構成データなので、この形式とは相性が悪い。
// (Auto にすると .ob が残っている間そちらを読みに行くことがある)
//
//==========================================================================================
#include "Engine/Graphics/RenderingPipeline/RenderingPipelineAsset/RenderingPipelineAsset.h"

namespace Engine::Resource
{
	class AssetDatabase;
}

namespace Engine::Graphics::Pipeline
{
	class PassMetaRegistry;

	namespace RenderingPipelineAssetIO
	{
		// 置き場 : 他のアセットと同じく Asset/ 以下に種類ごとのフォルダを掘る
		inline constexpr const char* ASSET_DIR = "Asset/RenderingPipeline/";

		/// <summary>
		/// 読み込み
		/// </summary>
		/// <param name="a_path">ファイルパス(拡張子は無視する)</param>
		/// <param name="a_pRegistry">生成できるパスの一覧(無いと空のアセットが返る)</param>
		/// <returns>読んだパイプライン</returns>
		RenderingPipelineAsset Read(const std::string& a_path, PassMetaRegistry* a_pRegistry);

		/// <summary>
		/// 書き出し(JSON のみ)
		/// </summary>
		/// <remarks>ノード座標は Pass が持っている。ImNodes 上で動かした位置を書き戻すのは呼ぶ側(エディター)の役</remarks>
		/// <param name="a_path">ファイルパス(拡張子は無視する)</param>
		/// <param name="a_asset">書くパイプライン</param>
		void Write(const std::string& a_path, RenderingPipelineAsset& a_asset);

		/// <summary>
		/// 作成 : 標準構成で書き出す(メタファイルと GUID は AssetDatabase の監視が用意する)
		/// </summary>
		/// <param name="a_assetDB">同名がすでにあるかを調べる先</param>
		/// <param name="a_path">Asset/RenderingPipeline/ 以下のディレクトリ名</param>
		/// <param name="a_name">ファイルとパイプラインの名前</param>
		/// <param name="a_pRegistry">生成できるパスの一覧</param>
		void Create(Resource::AssetDatabase& a_assetDB, const std::string& a_path, const std::string& a_name, PassMetaRegistry* a_pRegistry);
	}
}
