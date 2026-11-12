#pragma once
//==========================================================================================
// 旧アニメーター(Engine::Resource::AnimatorAsset)から新しい Animator への変換
//
// ・旧形式は「1アセット = 1グラフ」で、上半身は別のアセットを UpperAnimatorComponent が重ねていた。
//   新しい形式では1つのアニメーターのレイヤーにまとめる(基本 = レイヤー 0、上半身 = レイヤー 1)
// ・ノードには GUID を振り直し、矢印の遷移先は名前のハッシュから GUID へ付け替える
// ・パラメーターは基本と上半身の定義を合わせる(同じ名前は基本の定義を使う)
// ・加算ポーズのボーン定義(AdditiveBones)はここでは移さない。ポーズ処理の列へ移すのは計画の Step 7
//
// 旧形式を消すとき(計画の Step 9)に、このファイルごと消す。
//==========================================================================================
namespace Engine::Resource
{
	class AnimatorAsset;
	class Model;
	class ResourceManager;
}

namespace Engine::Graphics::Animation
{
	class Animator;

	namespace AnimatorLegacyConvert
	{
		/// <summary>
		/// 上に重ねていたレイヤー(旧 UpperAnimatorComponent の中身)
		/// </summary>
		struct LegacyUpperLayer
		{
			const Resource::AnimatorAsset* pAsset = nullptr;	// 上に重ねていたアニメーター
			UINT boneMaskHash = 0;								// 効かせていたボーンレイヤー(モデルの BoneMask の名前ハッシュ)。0 なら全身
			float weight = 1.0f;								// 効き
		};

		/// <summary>
		/// 旧アニメーターを新しいアニメーターへ変換する
		/// </summary>
		/// <remarks>
		/// アニメーションはモデルの中の番号(animID)のまま写すので、ハンドルは変換後に ResolveReferences で引く。
		/// 名前は基本のアセットのものを使う
		/// </remarks>
		/// <param name="a_base">基本のアニメーター(全身にかかる)</param>
		/// <param name="a_pUpper">上に重ねていたレイヤー。無ければ nullptr</param>
		/// <param name="a_pModel">参照モデル。ボーンレイヤーのハッシュから名前を引くのに使う(上のレイヤーが無ければ nullptr でよい)</param>
		/// <param name="a_rOut">書き込み先。中身は作り直す</param>
		/// <returns>変換できたら true。ボーンレイヤーの名前が引けないなど、写せないものがあったら false(ログに出す)</returns>
		bool Convert(const Resource::AnimatorAsset& a_base, const LegacyUpperLayer* a_pUpper, const Resource::Model* a_pModel, Animator& a_rOut);

		/// <summary>
		/// 旧アセットを変換し、旧ファイルの隣へ新しい形式(.ojanim / .obanim)で書き出す
		/// </summary>
		/// <remarks>
		/// 旧アセット・モデルを LoadImmediate で読むのでメインスレッドから呼ぶ。
		/// 書き出したファイルのメタ(GUID)は AssetDatabase の監視が作る。同じ名前の .ojanim があれば上書きする
		/// </remarks>
		/// <param name="a_rResourceManager">旧アセットとモデルを読む先(ファイルのパスもここのデータベースから引く)</param>
		/// <param name="a_baseGUID">基本のアニメーター</param>
		/// <param name="a_upperGUID">上に重ねていたアニメーター。無ければ無効な GUID</param>
		/// <param name="a_upperBoneMaskHash">上のレイヤーのボーンレイヤー</param>
		/// <param name="a_upperWeight">上のレイヤーの効き</param>
		/// <returns>書き出したファイルのパス(拡張子なし)。読めなかったときは空</returns>
		std::string ExportNextToLegacy(
			Resource::ResourceManager& a_rResourceManager,
			const Core::GUID& a_baseGUID,
			const Core::GUID& a_upperGUID,
			UINT a_upperBoneMaskHash,
			float a_upperWeight);
	}
}
