#include "Engine/Graphics/RenderingPipeline/IO/RenderingPipelineAssetIO.h"

#include "Engine/Graphics/RenderingPipeline/PassMetaRegistry/PassMetaRegistry.h"
#include "Engine/Graphics/RenderingPipeline/StandardPipeline/StandardPipeline.h"
#include "Engine/Resource/Manager/AssetDatabase/AssetDatabase.h"

namespace Engine::Graphics::Pipeline::RenderingPipelineAssetIO
{
	namespace
	{
		/// <summary>
		/// パスのアーカイブを JSON で開いて、パイプラインの Archive を通す
		/// </summary>
		/// <param name="a_mode">読むか書くか</param>
		/// <param name="a_path">ファイルパス(拡張子は無視する)</param>
		/// <param name="a_asset">読み書きするパイプライン</param>
		void ArchiveJson(Persistence::Archive::EMode a_mode, const std::string& a_path, RenderingPipelineAsset& a_asset)
		{
			Persistence::Archive _arch(
				a_mode, Core::File::GetDirFromPath(a_path), Core::File::GetFileNameWithoutExtension(a_path),
				RenderingPipelineAsset::EXTENSION, Persistence::Archive::EArchiveFormat::Json);
			a_asset.Archive(_arch);
		}
	}

	RenderingPipelineAsset Read(const std::string& a_path, PassMetaRegistry* a_pRegistry)
	{
		RenderingPipelineAsset _asset = {};

		// レジストリが無いとパスの実体を作り直せない。
		// 中身が空のまま返すと「読めているのにパスが1つも無い」状態になって原因が追いにくいので出しておく
		if (!a_pRegistry)
		{
			ENGINE_WARNING("[RenderingPipelineAssetIO] PassMetaRegistry が無いため読み込めません : %s", a_path.c_str());
			return _asset;
		}

		_asset.SetMetaRegistry(a_pRegistry);
		_asset.SetName(Core::File::GetFileNameWithoutExtension(a_path));
		ArchiveJson(Persistence::Archive::EMode::Load, a_path, _asset);
		return _asset;
	}

	void Write(const std::string& a_path, RenderingPipelineAsset& a_asset)
	{
		ArchiveJson(Persistence::Archive::EMode::Save, a_path, a_asset);
	}

	void Create(Resource::AssetDatabase& a_assetDB, const std::string& a_path, const std::string& a_name, PassMetaRegistry* a_pRegistry)
	{
		const std::string _basePath = std::string(ASSET_DIR) + a_path + "/" + a_name;

		// すでにないかチェック
		if (a_assetDB.GetGUIDFromFilePath(_basePath) != Core::DEFAULT_GUID)
		{
			ENGINE_LOG("すでに作成済みのパイプラインです : %s", _basePath.c_str());
			return;
		}

		// 書き出すだけでよい。
		// メタファイルとGUIDは、AssetDatabase の監視が新しいファイルを見つけて用意する
		RenderingPipelineAsset _asset = {};
		_asset.SetMetaRegistry(a_pRegistry);
		_asset.SetName(a_name);

		// 中身は標準構成(既存の描画と同じ流れ)から始める。
		// 空で作ると何も映らないので、まず絵が出る状態を土台にして、
		// そこから要らないパスを外していく形にしている
		if (a_pRegistry) BuildStandardPipeline(_asset, *a_pRegistry);

		Write(_basePath, _asset);
	}
}
