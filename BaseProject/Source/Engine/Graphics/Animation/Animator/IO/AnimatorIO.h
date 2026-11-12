#pragma once
//==========================================================================================
// ファイルの読み書きは IO の関数だけが受け持つ(データ型にはファイルを触る処理を置かない)。
//   Read  : ファイル → データ(GUID と番号まで。ハンドルの解決はしない)
//   Write : データ → ファイル(.oj* と .ob* の両方)
// 参照の解決(GUID → ハンドル)は読み込み側が Animator::ResolveReferences で行う。
//
// 拡張子は旧 AnimatorAsset と同じ .ojstet / .obstet。中身の版(Animator::FORMAT_VERSION)で見分け、
// 版を持たない旧形式は読まない(旧形式は AnimatorLegacyConvert で変換する)。
//==========================================================================================
namespace Engine::Resource { class ResourceManager; }

namespace Engine::Graphics::Animation
{
	class Animator;

	namespace AnimatorIO
	{
		// 種別の拡張子の残り(.ojstet / .obstet)
		inline constexpr const char* EXTENSION = "stet";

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
	}
}
