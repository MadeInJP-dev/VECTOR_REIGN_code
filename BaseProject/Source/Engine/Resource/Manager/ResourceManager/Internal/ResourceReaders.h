#pragma once
//==========================================================================================
//
// ResourceReaders(ResourceManager の内部用。ResourceManager.cpp だけが読む)
//
// ResourceManager がファイルからリソースを作るときの、種別ごとの読み方の表。どの種別も同じ3段で読む。
//
//   1. Read               : ファイル → データ(各種別の XxxIO::Read。ファイルに触るのはここだけ)
//   2. Upload             : GPU に置く種別(Texture / Font、モデルの中のメッシュなど)だけ、Read の中で
//                           ビルドのバッチを開いて GPU へ送る
//   3. ResolveReferences  : データが持つ GUID を、他のリソースのハンドルへ引き当てる
//                           (データ型が ResolveReferences を持っていれば呼ぶ)
//
// 種別ごとに書くのは 1〜2 の ResourceReader<T>::Read だけ。3 は持っているかどうかで自動で決まる。
// 呼ぶのは ResourceManager::BuildIntoSlot だけなので、使う側はこのファイルも各 IO も読まなくてよい。
//
//==========================================================================================
#include "Engine/Resource/Data/Model/IO/ModelIO.h"
#include "Engine/Resource/Data/Texture/IO/TextureIO.h"
#include "Engine/Resource/Data/AnimatorAsset/IO/AnimatorAssetIO.h"
#include "Engine/Graphics/Animation/Animator/IO/AnimatorIO.h"
#include "Engine/Resource/Data/Shader/IO/ShaderIO.h"
#include "Engine/Resource/Data/Particles/IO/ParticlesIO.h"
#include "Engine/Resource/Data/Material/IO/MaterialIO.h"
#include "Engine/Resource/Data/Prefab/Prefab.h"
#include "Engine/Resource/Data/Prefab/IO/PrefabIO.h"
#include "Engine/Resource/Data/EffectPrefab/EffectPrefab.h"
#include "Engine/Resource/Data/EffectPrefab/IO/EffectPrefabIO.h"
#include "Engine/Resource/Data/Sound/IO/SoundIO.h"
#include "Engine/Resource/Data/EffectAsset/IO/EffectAssetIO.h"
#include "Engine/Resource/Data/Font/IO/FontIO.h"
#include "Engine/Resource/Data/UIMaterial/IO/UIMaterialIO.h"
#include "Engine/Resource/Data/UIPreset/IO/UIPresetIO.h"

// レンダリングパイプライン : Engine::Resource ではなく Engine::Graphics::Pipeline に居る
#include "Engine/Graphics/RenderingPipeline/IO/RenderingPipelineAssetIO.h"

#include "Engine/Resource/Common/ScopedResourceBuild.h"

namespace Engine::Resource
{
	//======================================================================================
	// 1〜2. ファイルからデータを作る(種別ごとに特殊化する)
	//
	// a_ctx には必ず登録先のマネージャーとアセットデータベースが載っている。
	// GPU のバッチ(pDevice など)は載っていないことがあるので、GPU に置く種別は
	// ResourceBuildScope で「渡されていればそれ、無ければその場で開く」にすること
	//======================================================================================
	template<typename T>
	struct ResourceReader
	{
		/// <summary>
		/// ファイルからデータを作る
		/// </summary>
		/// <param name="a_path">ファイルパス</param>
		/// <param name="a_ctx">読み込みの文脈</param>
		/// <returns>読んだデータ</returns>
		static T Read(const std::string& /*a_path*/, const ResourceBuildContext& /*a_ctx*/)
		{
			// 特殊化されていない型で LoadImmediate<T> が呼ばれたらコンパイルを止める
			static_assert(sizeof(T) == 0, "特殊化されていない型の ResourceReader が呼ばれました。ResourceReader を特殊化してください。");
			return T();
		}
	};

	//--------------------------------------------------------------------------------------
	// CPU だけのデータ : XxxIO::Read をそのまま呼ぶ
	//--------------------------------------------------------------------------------------
	template<> struct ResourceReader<AnimatorAsset>
	{
		static AnimatorAsset Read(const std::string& a_path, const ResourceBuildContext& /*a_ctx*/) { return AnimatorAssetIO::Read(a_path); }
	};
	template<> struct ResourceReader<Graphics::Animation::Animator>
	{
		static Graphics::Animation::Animator Read(const std::string& a_path, const ResourceBuildContext& /*a_ctx*/) { return Graphics::Animation::AnimatorIO::Read(a_path); }
	};
	template<> struct ResourceReader<ParticlesAsset>
	{
		static ParticlesAsset Read(const std::string& a_path, const ResourceBuildContext& /*a_ctx*/) { return ParticlesAssetIO::Read(a_path); }
	};
	template<> struct ResourceReader<Material>
	{
		static Material Read(const std::string& a_path, const ResourceBuildContext& /*a_ctx*/) { return MaterialIO::Read(a_path); }
	};
	template<> struct ResourceReader<EffectAsset>
	{
		static EffectAsset Read(const std::string& a_path, const ResourceBuildContext& /*a_ctx*/) { return EffectAssetIO::Read(a_path); }
	};
	template<> struct ResourceReader<UIMaterial>
	{
		static UIMaterial Read(const std::string& a_path, const ResourceBuildContext& /*a_ctx*/) { return UIMaterialIO::Read(a_path); }
	};
	template<> struct ResourceReader<UIPreset>
	{
		static UIPreset Read(const std::string& a_path, const ResourceBuildContext& /*a_ctx*/) { return UIPresetIO::Read(a_path); }
	};
	template<> struct ResourceReader<Shader>
	{
		static Shader Read(const std::string& a_path, const ResourceBuildContext& /*a_ctx*/) { return ShaderIO::Read(a_path); }
	};

	//--------------------------------------------------------------------------------------
	// 読むのに他のものが要るデータ
	//--------------------------------------------------------------------------------------
	// サウンド : 音を鳴らすエンジンが要る
	template<> struct ResourceReader<Sound>
	{
		static Sound Read(const std::string& a_path, const ResourceBuildContext& a_ctx) { return SoundIO::Read(a_path, a_ctx.pAudioEngine); }
	};

	// プレハブ : コンポーネントの型を引くワールドが要る
	template<> struct ResourceReader<Prefab>
	{
		static Prefab Read(const std::string& a_path, const ResourceBuildContext& a_ctx) { return PrefabIO::Read(a_path, PrefabIO::FindWorld(&a_ctx)); }
	};
	template<> struct ResourceReader<EffectPrefab>
	{
		static EffectPrefab Read(const std::string& a_path, const ResourceBuildContext& a_ctx) { return EffectPrefabIO::Read(a_path, PrefabIO::FindWorld(&a_ctx)); }
	};

	// レンダリングパイプライン : 保存されているのはパスの型IDだけなので、実体を作り直すのにレジストリが要る
	template<> struct ResourceReader<Graphics::Pipeline::RenderingPipelineAsset>
	{
		static Graphics::Pipeline::RenderingPipelineAsset Read(const std::string& a_path, const ResourceBuildContext& a_ctx)
		{
			// レジストリはビルドのバッチと一緒に載ってくる(GraphicsEngine が持ち主)。
			// バッチを持たない経路(非同期ロードなど)では載っていないので、ここで開いて受け取る
			ResourceBuildScope _scope(&a_ctx);
			return Graphics::Pipeline::RenderingPipelineAssetIO::Read(a_path, _scope.GetContext().pPassMetaRegistry);
		}
	};

	//--------------------------------------------------------------------------------------
	// GPU に置くデータ : 読んだら、バッチを開いて送る
	//--------------------------------------------------------------------------------------
	// テクスチャ : 画像の読み込みとリソースの作成が分けられない(DirectXTex が作る)ので、IO が両方やる
	template<> struct ResourceReader<Texture>
	{
		static Texture Read(const std::string& a_path, const ResourceBuildContext& a_ctx) { return TextureIO::Read(a_path, &a_ctx); }
	};

	// フォント
	template<> struct ResourceReader<Font>
	{
		static Font Read(const std::string& a_path, const ResourceBuildContext& a_ctx)
		{
			// 読めなかったときは空のまま返す。使う側は Font::IsValid() を見て描画を諦める
			Font _font = FontIO::Read(a_path);
			if (!_font.Upload(&a_ctx)) return _font;

			// 半角の英数字・記号は必ず出るので、読み込みのバッチに相乗りさせて焼いておく。
			// ここで一度でも Flush が走れば、アトラス全面の0クリアも一緒に転送される
			_font.PreloadAscii(&a_ctx);
			return _font;
		}
	};

	// モデル : glTF の分解・LOD の読み込みまで含むので、専用の ModelIO が受け持つ
	template<> struct ResourceReader<Model>
	{
		static Model Read(const std::string& a_path, const ResourceBuildContext& a_ctx) { return ModelIO::Read(a_path, a_ctx); }
	};

	//--------------------------------------------------------------------------------------
	// モデルの中だけにあるデータ : ファイルからは読まない(モデルを読むと中身として登録される)
	//
	// 型を知らないままの読み込み(RequestLoadByGUID)はすべての種別を作るので、特殊化だけは要る
	//--------------------------------------------------------------------------------------
	template<> struct ResourceReader<Mesh>
	{
		static Mesh Read(const std::string& a_path, const ResourceBuildContext& /*a_ctx*/)
		{
			ENGINE_WARNING("[Resource] メッシュはモデルの中だけにあります(単独では読めません) : %s", a_path.c_str());
			return Mesh();
		}
	};
	template<> struct ResourceReader<AnimationData>
	{
		static AnimationData Read(const std::string& a_path, const ResourceBuildContext& /*a_ctx*/)
		{
			ENGINE_WARNING("[Resource] アニメーションはモデルの中だけにあります(単独では読めません) : %s", a_path.c_str());
			return AnimationData();
		}
	};

	//======================================================================================
	// 3. 参照の解決
	//======================================================================================
	namespace Internal
	{
		/// <summary>
		/// データが ResolveReferences を持っていれば呼ぶ(文脈を取るものとマネージャーを取るものがある)
		/// </summary>
		/// <param name="a_data">読んだデータ</param>
		/// <param name="a_ctx">読み込みの文脈</param>
		template<typename T>
		void ResolveReferences(T& a_data, const ResourceBuildContext& a_ctx)
		{
			if constexpr (requires { a_data.ResolveReferences(a_ctx); })
			{
				a_data.ResolveReferences(a_ctx);
			}
			else if constexpr (requires { a_data.ResolveReferences(*a_ctx.pResourceManager); })
			{
				a_data.ResolveReferences(*a_ctx.pResourceManager);
			}
		}
	}

	//======================================================================================
	// ResourceManager::BuildIntoSlot から呼ぶ入口
	//======================================================================================
	namespace Internal
	{
		/// <summary>
		/// ファイルからリソースを作る : Read(→ Upload)→ ResolveReferences
		/// </summary>
		/// <param name="a_path">ファイルパス</param>
		/// <param name="a_ctx">読み込みの文脈(登録先のマネージャーが必ず載っている)</param>
		/// <returns>作ったリソース</returns>
		template<typename T>
		T ReadResource(const std::string& a_path, const ResourceBuildContext& a_ctx)
		{
			T _data = ResourceReader<T>::Read(a_path, a_ctx);
			ResolveReferences(_data, a_ctx);
			return _data;
		}
	}
}
