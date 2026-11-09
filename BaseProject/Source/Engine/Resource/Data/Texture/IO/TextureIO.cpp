#include "TextureIO.h"

#include "Engine/Resource/Manager/AssetDatabase/AssetDatabase.h"
#include "Engine/Resource/Manager/ResourceManager/ResourceManager.h"

#include "Engine/Resource/Common/ScopedResourceBuild.h"
#include "Importer/TextureImporter.h"

#pragma warning(push, 0)
#include <DirectXTex.h>
#pragma warning(pop)

namespace Engine::Resource
{
	Handle<Texture> TextureIO::Create(const TextureCreateDesc& a_initData, const ResourceBuildContext* a_pContext)
	{
		// ビューの置き場はコンテキストから引く : 渡されていなければその場で開く
		ResourceBuildScope _scope(a_pContext);

		// テクスチャ作成
		Texture _tex;
		_tex.Create(_scope.GetContext().pHeapManager, a_initData);

		// リソースマネージャーに登録
		auto _handle = _scope.GetContext().pResourceManager->Add(std::move(_tex));

		ENGINE_LOG("テクスチャが作成されました");

		return _handle;
	}

	Texture TextureIO::Read(const std::string& a_path, const ResourceBuildContext* a_pContext)
	{
		ResourceBuildScope _scope(a_pContext);
		const ResourceBuildContext& _ctx = _scope.GetContext();

		Texture _tex = {};

		// テクスチャの読み込み
		ComPtr<ID3D12Resource> _cpRes = ImportTexture(_ctx, a_path);
		if (_cpRes)
		{
			_tex.CreateFromResource(_ctx.pHeapManager, _cpRes, a_path);
			return _tex;
		}

		// 読み込み失敗時は白のテクスチャを作る
		_cpRes = DefaultTexture(_ctx, TexColor::WHITE);
		_tex.CreateFromResource(_ctx.pHeapManager, _cpRes, a_path + "Default");
		return _tex;
	}

	void TextureIO::ConvertToDDS(const std::string& a_srcPath)
	{
		ENGINE_LOG("[Texture] DDS へ変換 : %s", a_srcPath.c_str());

		std::wstring _wSrcPath = Core::String::ToWideString(a_srcPath);

		DirectX::TexMetadata _metaData;
		DirectX::ScratchImage _image;

		// 元の画像の読み込み
		DirectX::LoadFromWICFile(
			_wSrcPath.c_str(),
			DirectX::WIC_FLAGS_NONE,
			&_metaData,
			_image
		);

		// ミップマップ作成
		DirectX::ScratchImage _mipChain;
		DirectX::GenerateMipMaps(
			_image.GetImages(),_image.GetImageCount(),_image.GetMetadata(),
			DirectX::TEX_FILTER_DEFAULT,
			0,
			_mipChain
		);

		// GPU用フォーマットにブロック圧縮 : BC7
		DirectX::ScratchImage _compressedImage;
		DirectX::Compress(
			_mipChain.GetImages(),_mipChain.GetImageCount(),_mipChain.GetMetadata(),
			DXGI_FORMAT_BC7_UNORM, // アルファあり・なし両対応の高画質圧縮形式
			DirectX::TEX_COMPRESS_PARALLEL | DirectX::TEX_COMPRESS_BC7_QUICK,
			1.0f,
			_compressedImage
		);

		// 保存先パスの作成
		std::string _dir = Core::File::GetDirFromPath(a_srcPath);
		std::string _name = Core::File::GetFileNameWithoutExtension(a_srcPath);
		std::string _fullDestPath = _dir + "/" + _name + ".dds";
		std::wstring _wDstPath = Core::String::ToWideString(_fullDestPath);

		// DDSとして保存
		DirectX::SaveToDDSFile(
			_compressedImage.GetImages(),_compressedImage.GetImageCount(),_compressedImage.GetMetadata(),
			DirectX::DDS_FLAGS_NONE,_wDstPath.c_str()
		);
	}
	Texture TextureIO::CreateColorTexture(const Math::Color& a_color, const ResourceBuildContext& a_ctx)
	{
		std::string _name = "ColorTex_";
		// カラーチェック
		if (a_color == TexColor::WHITE)
		{
			_name += "WHITE";
		}
		else if (a_color == TexColor::BLACK)
		{
			_name += "BLACK";
		}
		else if (a_color == TexColor::NORMAL)
		{
			_name += "NORMAL";
		}
		else if (a_color == TexColor::ORM)
		{
			_name += "ORM";

		}

		// テクスチャ作成
		Texture _tex;
		_tex.Create(a_ctx, _name, a_color);

		return _tex;
	}
	Core::GUID TextureIO::GetColorGUID(const Math::Color& a_color)
	{
		if (a_color == TexColor::WHITE)  return Core::GUID(WHITE_TEXTURE_GUIDSTR);
		if (a_color == TexColor::BLACK)  return Core::GUID(BLACK_TEXTURE_GUIDSTR);
		if (a_color == TexColor::NORMAL) return Core::GUID(NORMAL_TEXTURE_GUIDSTR);
		if (a_color == TexColor::ORM)    return Core::GUID(ORM_TEXTURE_GUIDSTR);

		// 未知の色の場合は適当なハッシュをGUIDにするなどの処理
		return Core::GUID();
	}

	Handle<Texture> TextureIO::LoadTexture(
		const Core::GUID& a_guid,
		const Math::Color& a_defaultColor,
		const ResourceBuildContext* a_pContext
	)
	{
		// 参照するマネージャーはコンテキストから引く
		// 登録先はコンテキストで決まる。手元にバッチが無いなら MakeManagerOnlyContext で作って渡すこと
		if (!a_pContext || !a_pContext->pResourceManager)
		{
			ENGINE_ERRLOG(false, "[TextureIO] 読み込み先(ResourceManager)が渡されていません");
			return {};
		}
		auto& _resourceManager = *a_pContext->pResourceManager;
		auto& _assetDb = a_pContext->pAssetDatabase ? *a_pContext->pAssetDatabase : _resourceManager.RefAssetDatabase();

		// AssetDatabaseに存在する有効なGUIDなら、統合ロード処理へ投げる
		if (_assetDb.IsValid(a_guid))
		{
			return _resourceManager.LoadImmediate<Texture>(a_guid, a_pContext);
		}

		// ---- 無効なGUIDフォールバック処理 ----
		// 色に対応する専用のGUIDを取得
		Core::GUID _colorGuid = GetColorGUID(a_defaultColor);

		// すでに同じ色のテクスチャが作られていないかキャッシュをチェック
		Handle<Texture> _handle = _resourceManager.GetCache<Texture>(_colorGuid);

		if (_handle == Handle<Texture>())
		{
			// まだ誰もこの色のテクスチャを作っていなければ、実体を生成
			ResourceBuildScope _scope(a_pContext);
			Texture _newTex = CreateColorTexture(a_defaultColor, _scope.GetContext());

			//------------------------------------------------------------------
			// 生成した実体を、色専用のGUIDと一緒にResourceManagerに登録する。
			// 色のテクスチャは小さく、どのシーンのマテリアルも使い回すので、エンジンの場の持ち物にする
			// (2回目からはキャッシュを返すだけで、読み込みの場を通らないため)
			//------------------------------------------------------------------
			Resource::ScopedLoadScope _loadScope(Resource::PERSISTENT_LOAD_SCOPE);
			_handle = _resourceManager.AddResourceAndGUID(std::move(_newTex), _colorGuid);
		}

		return _handle;
	}
}