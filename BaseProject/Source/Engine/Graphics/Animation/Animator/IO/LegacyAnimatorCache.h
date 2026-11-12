#pragma once
//==========================================================================================
// LegacyAnimatorCache
//
// 移行の間だけ使う、旧アニメーターを変換したものの置き場(ワールドのリソース)。
// アセットのファイルを書き換えずに新しいアニメーターで動かすため、旧アセットを読み込み時に
// メモリの中で変換して持つ。同じ組み合わせ(基本+上半身+ボーンレイヤー+重み)は1つを共有する。
//
// ・Request はメインスレッドから(Start)。旧アセット・モデルを LoadImmediate で読み、参照も解決する
// ・返すポインタはワールドがある間ずっと有効(要素は unique_ptr で持ち、消さない)
// ・アセットのファイルを新しい形式へ変換したら(計画の Step 7)、このクラスごと消す
//==========================================================================================
namespace Engine::Resource { class ResourceManager; }

namespace Engine::Graphics::Animation
{
	class Animator;

	class LegacyAnimatorCache
	{
	public:

		LegacyAnimatorCache();
		~LegacyAnimatorCache();
		NON_COPYABLE_MOVABLE(LegacyAnimatorCache);

		/// <summary>
		/// 旧アニメーターの組み合わせに対する、変換したアニメーターを返す。無ければ変換して作る
		/// </summary>
		/// <remarks>メインスレッドから呼ぶ(旧アセットとモデルを LoadImmediate で読む)</remarks>
		/// <param name="a_rResourceManager">旧アセットとモデルを読む先</param>
		/// <param name="a_baseGUID">基本のアニメーター(旧 AnimatorComponent)</param>
		/// <param name="a_upperGUID">上に重ねていたアニメーター(旧 UpperAnimatorComponent)。無ければ無効な GUID</param>
		/// <param name="a_upperBoneMaskHash">上のレイヤーのボーンレイヤー</param>
		/// <param name="a_upperWeight">上のレイヤーの効き</param>
		/// <returns>変換したアニメーター。基本のアセットが読めなければ nullptr</returns>
		const Animator* Request(
			Resource::ResourceManager& a_rResourceManager,
			const Core::GUID& a_baseGUID,
			const Core::GUID& a_upperGUID,
			UINT a_upperBoneMaskHash,
			float a_upperWeight);

	private:

		// 組み合わせのキー
		struct Key
		{
			Core::GUID baseGUID = {};
			Core::GUID upperGUID = {};
			UINT upperBoneMaskHash = 0;
			float upperWeight = 0.0f;

			bool operator==(const Key& a_other) const
			{
				return baseGUID == a_other.baseGUID && upperGUID == a_other.upperGUID
					&& upperBoneMaskHash == a_other.upperBoneMaskHash && upperWeight == a_other.upperWeight;
			}
		};

		// キーのハッシュ
		struct KeyHash
		{
			size_t operator()(const Key& a_key) const noexcept
			{
				size_t _hash = a_key.baseGUID.Hash();
				_hash = _hash * 31 + a_key.upperGUID.Hash();
				_hash = _hash * 31 + a_key.upperBoneMaskHash;
				_hash = _hash * 31 + std::hash<float>()(a_key.upperWeight);
				return _hash;
			}
		};

	private:

		std::unordered_map<Key, std::unique_ptr<Animator>, KeyHash> m_animators = {};
	};
}
