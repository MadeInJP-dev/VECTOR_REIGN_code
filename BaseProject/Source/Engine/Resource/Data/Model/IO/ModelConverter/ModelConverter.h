#pragma once

#include "Engine/Resource/Data/Model/IO/Parser/ParserStruct.h"

namespace Engine::Resource
{
	class ResourceManager;
}

namespace Engine::Resource::Converter
{
	class ModelConverter
	{
	public:
		ModelConverter() = default;
		~ModelConverter() = default;

		/// <summary>
		/// 加工済みの中間素材をエンジン側の仕様に合わせて詰め替え
		/// </summary>
		/// <param name="a_ctx">ビルドコンテキスト : GPUリソースの構築先</param>
		/// <param name="a_filePath">モデルパス</param>
		/// <param name="a_rawModel">加工済みの中間素材</param>
		/// <returns>エンジン形式のモデルデータ</returns>
		static ModelData ConvertModelData(
			const ResourceBuildContext& a_ctx,
			const std::string& a_filePath,
			const Parse::RawModel& a_rawModel
		);

		/// <summary>
		/// 指定したモデルファイルをbinary、DDSなどに変換したファイルを作る。
		/// </summary>
		// a_resourceManager : 変換元の実体を引く先。保存先のパスはこの中のアセットデータベースで引く(中身はモデルのファイルへ一緒に書く)
		static bool ConvertModelDataToBinary(ResourceManager& a_resourceManager, const std::string& a_filePath);		// ファイルパスから
		static bool ConvertModelDataToBinary(ResourceManager& a_resourceManager, const Core::GUID& a_guid);			// guidから
		static bool ConvertModelDataToBinary(ResourceManager& a_resourceManager, const Handle<Model>& a_modelHandle);	// ハンドルから

		/// <summary>
		/// 読み込み済みのモデルを書き直す(ボーンレイヤー・LOD・マテリアルの既定などの編集結果)。
		/// テクスチャの DDS 化はしない
		/// </summary>
		static bool SaveModelAsset(ResourceManager& a_resourceManager, const Core::GUID& a_guid);

	private:

		// テクスチャを DDS にする(ファイルを持たないものは何もしない)
		static void ConvertTexture(ResourceManager& a_resourceManager, const Core::GUID& a_guid);
	};
}
