#pragma once
//==========================================================================================
// ファイルの読み書きは IO の関数だけが受け持つ(データ型にはファイルを触る処理を置かない)。
//   Read  : ファイル → データ(GUID と番号まで。ハンドルの解決はしない)
//   Write : データ → ファイル(.oj* と .ob* の両方)
// 参照の解決(GUID → ハンドル)は読み込み側が Animator::ResolveReferences で行う。
//
// 拡張子は .ojanim / .obanim(アセットの種別 Animator)。旧 AnimatorAsset(.ojstet)とは別のファイルにして、
// 移行の間も main(旧形式で読む)が動くようにした。旧形式は AnimatorLegacyConvert で変換する。
// 中身の版(Animator::FORMAT_VERSION)が違うものは読まない。
//==========================================================================================
namespace Engine::Resource { class ResourceManager; }

namespace Engine::Graphics::Animation
{
	class Animator;

	namespace AnimatorIO
	{
		// 種別の拡張子の残り(.ojanim / .obanim)
		inline constexpr const char* EXTENSION = "anim";

		/// <summary>
		/// 読み込み(参照モデルとアニメーションは Animator::ResolveReferences で引く)
		/// </summary>
		/// <param name="a_path">ファイルパス(拡張子は無視する)</param>
		/// <param name="a_format">読む形式。既定は起動設定に従う</param>
		/// <returns>読んだアニメーター。旧形式や読めないときは空</returns>
		Animator Read(const std::string& a_path, Persistence::Archive::EArchiveFormat a_format = Persistence::Archive::EArchiveFormat::Auto);

		/// <summary>
		/// 書き出し : アニメーションのハンドルから番号を書き戻してから書く(.oj と .ob の両方)
		/// </summary>
		/// <param name="a_path">ファイルパス(拡張子は無視する)</param>
		/// <param name="a_rAnimator">書くアニメーター(番号を書き戻すので const にしない)</param>
		/// <param name="a_resourceManager">参照モデルからアニメーションの番号を引く先</param>
		void Write(const std::string& a_path, Animator& a_rAnimator, const Resource::ResourceManager& a_resourceManager);

		/// <summary>
		/// 書き出し : ハンドルを持っていない(読んだまま・変換したまま)アニメーターを、番号のまま書く
		/// </summary>
		/// <param name="a_path">ファイルパス(拡張子は無視する)</param>
		/// <param name="a_rAnimator">書くアニメーター</param>
		void WriteRaw(const std::string& a_path, Animator& a_rAnimator);

		/// <summary>
		/// 作成 : 基本レイヤーを1枚持つ空のアニメーターを書き出す(メタファイルは AssetDatabase の監視が作る)
		/// </summary>
		/// <param name="a_rResourceManager">同名のものが無いかを見る先</param>
		/// <param name="a_path">Asset/StateMachine/ の下のフォルダ名</param>
		/// <param name="a_name">ファイルとアニメーターの名前</param>
		void Create(Resource::ResourceManager& a_rResourceManager, const std::string& a_path, const std::string& a_name);
	}
}
