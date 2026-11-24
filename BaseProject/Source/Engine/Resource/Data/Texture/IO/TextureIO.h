#pragma once

namespace Engine::Resource
{
	//======================================================================================
	// テクスチャの読み込み・作成
	//
	// Texture は GPU のリソースそのものなので、読み込みは CPU だけでは終わらない。
	// ファイルを読むのはここだけで、Texture は作ったリソースを預かるだけにしてある
	//======================================================================================
	namespace TextureIO
	{
		
		/// <summary>
		/// テクスチャの作成 : フライウェイトではないので呼び出し回数に注意
		/// </summary>
		/// <param name="a_initData">作成用構造体</param>
		/// <param name="a_pContext">ビルドコンテキスト : ビューの置き場はここから引く</param>
		/// <returns>リソースマネージャーに登録されたハンドル</returns>
		Handle<Texture> Create(
			const TextureCreateDesc& a_initData,
			const ResourceBuildContext* a_pContext = nullptr
		);

		/// <summary>
		/// ファイルを読んでテクスチャを作る。読めなければ白のテクスチャにする
		/// </summary>
		/// <param name="a_path">ファイルパス</param>
		/// <param name="a_pContext">ビルドコンテキスト : ビューの置き場はここから引く</param>
		/// <returns>テクスチャの実体</returns>
		Texture Read(
			const std::string& a_path,
			const ResourceBuildContext* a_pContext = nullptr
		);

		/// <summary>
		/// 元の画像(PNG など)から、ミップを作って BC7 に圧縮した DDS を横に書き出す
		/// </summary>
		/// <param name="a_srcPath">元の画像のパス(書き出し先は同じ名前の .dds)</param>
		void ConvertToDDS(const std::string& a_srcPath);

		/// <summary>
		/// デフォルトカラーを指定してテクスチャを読み込める
		/// </summary>
		/// <param name="a_guid">読み込みたいテクスチャGUID</param>
		/// <param name="a_defaultColor">読み込めなかったときのためのテクスチャカラー</param>
		/// <param name="a_pContext">ビルドコンテキスト : 参照するマネージャーはここから引く</param>
		/// <returns>リソースマネージャーに登録されたハンドル</returns>
		Handle<Texture> LoadTexture(
			const Core::GUID& a_guid,
			const Math::Color& a_defaultColor,
			const ResourceBuildContext* a_pContext = nullptr
		);

		// ---- 内部用 ----
		/// <summary>色からGUIDを返す</summary>
		Core::GUID GetColorGUID(const Math::Color& a_color);
		/// <summary>単色テクスチャ作成</summary>
		Texture CreateColorTexture(const Math::Color& a_color, const ResourceBuildContext& a_ctx);
	}
}