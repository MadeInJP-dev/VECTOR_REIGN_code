#pragma once

#include "../AnimatorParam.h"
#include "Engine/Resource/Data/Model/ModelPartIndex.h"

namespace Engine::Resource
{
	class Model;
	struct AnimationData;
}

namespace Engine::Graphics::Animation
{
	class AnimatorGraph;

	/// <summary>
	/// レイヤーの重ね方
	/// </summary>
	enum class ELayerBlend
	{
		Override,	// 下までの結果を、このレイヤーのポーズへ重みの分だけ寄せる
		Additive	// クリップの最初のフレームとの差を、下までの結果に足す(反動など)
	};

	/// <summary>
	/// レイヤーの中身
	/// </summary>
	enum class ELayerKind
	{
		StateGraph,	// ステートグラフで遷移しながら再生する(基本・上半身)
		OneShot		// トリガーで1本のクリップを頭から1回だけ再生する(反動など)
	};

	//===========================================
	// 単発のレイヤーで再生するクリップ
	//===========================================
	struct OneShotClip
	{
		uint32_t animID = 0;								// モデルの中のアニメーションの番号(保存用。0 なら無し)
		Resource::AnimationIndex animIndex = {};			// 再生するアニメーション(モデルの中の番号。読み込み時に animID から引き当てる)
		UINT triggerParamHash = 0;							// 再生のきっかけにする Trigger パラメーター(0 なら無し)
		float speed = 1.0f;									// 再生速度
		float fadeInTime = 0.05f;							// 重みを 0 → 1 にする時間(秒)
		float fadeOutTime = 0.1f;							// クリップの終わりで重みを 1 → 0 にする時間(秒)

		/// <summary>
		/// 保存・読み込み
		/// </summary>
		/// <param name="a_ar">保存先・読み込み元</param>
		void Archive(Persistence::Archive& a_ar);
	};

	//===========================================
	// アニメーションレイヤー(設計図)
	//
	// モデル側に登録されているボーンレイヤー(BoneMask)で範囲を絞り、
	// ステートグラフか単発のクリップでポーズを作る。重ね方は上書きか加算。
	// ベース、上半身は常に動く想定で、反動などのために単発のレイヤーも用意できるようにする。
	//
	// ポーズの計算はアニメーターのインスタンス側(レイヤーごとのバッファ)で行い、ここは設定だけを持つ。
	// 親のアニメーターへのポインタは持たない。アニメーターはムーブされるので指す先が古くなるため。
	// パラメーターの定義など親の持ち物が要る処理には、引数で渡す。
	//===========================================
	class AnimatorLayer
	{
	public:

		// アニメーターが unique_ptr で持つのでムーブもしない(グラフが空のレイヤーを作らないため)
		AnimatorLayer();
		~AnimatorLayer();
		NON_COPYABLE_NON_MOVABLE(AnimatorLayer);

		//--------------------------------------------------------------------------------------------
		// 設定
		//--------------------------------------------------------------------------------------------

		/// <summary>レイヤーの名前を返す(エディターの表示と、ゲーム側から引くときに使う)</summary>
		const std::string& GetName() const { return m_name; }

		/// <summary>レイヤーの名前を変える</summary>
		/// <param name="a_name">新しい名前</param>
		void SetName(const std::string& a_name) { m_name = a_name; }

		/// <summary>
		/// 効かせるボーンレイヤーを、モデルの BoneMask の名前で決める
		/// </summary>
		/// <param name="a_boneMaskName">BoneMask の名前。空なら全身に効く</param>
		void SetBoneMask(const std::string& a_boneMaskName);

		/// <summary>ボーンレイヤーの名前を返す。空なら全身</summary>
		const std::string& GetBoneMaskName() const { return m_boneMaskName; }

		/// <summary>ボーンレイヤーの名前のハッシュを返す(Model::FindBoneMask で引く)。0 なら全身</summary>
		UINT GetBoneMaskHash() const { return m_boneMaskHash; }

		/// <summary>重ね方を返す</summary>
		ELayerBlend GetBlend() const { return m_blend; }

		/// <summary>重ね方を変える</summary>
		/// <param name="a_blend">上書きか加算</param>
		void SetBlend(ELayerBlend a_blend) { m_blend = a_blend; }

		/// <summary>固定の重み(0〜1)を返す。重みのパラメーターがあるときは、その値に掛ける</summary>
		float GetWeight() const { return m_weight; }

		/// <summary>固定の重みを変える</summary>
		/// <param name="a_weight">0〜1</param>
		void SetWeight(float a_weight) { m_weight = a_weight; }

		/// <summary>重みに掛ける Float パラメーターのハッシュを返す。0 なら固定の重みだけ</summary>
		UINT GetWeightParamHash() const { return m_weightParamHash; }

		/// <summary>重みに掛ける Float パラメーターを変える</summary>
		/// <param name="a_hash">パラメーター名のハッシュ。0 で外す</param>
		void SetWeightParamHash(UINT a_hash) { m_weightParamHash = a_hash; }

		/// <summary>中身の種類を返す</summary>
		ELayerKind GetKind() const { return m_kind; }

		/// <summary>中身の種類を変える。使わなくなった側の中身も消さずに残す</summary>
		/// <param name="a_kind">ステートグラフか単発</param>
		void SetKind(ELayerKind a_kind) { m_kind = a_kind; }

		//--------------------------------------------------------------------------------------------
		// 中身
		//--------------------------------------------------------------------------------------------

		/// <summary>ステートグラフを返す。種類が OneShot のときも持っている(種類を戻しても消えないように)</summary>
		const AnimatorGraph& GetGraph() const { return *m_upGraph; }

		/// <summary>ステートグラフを返す(エディターで書き換える)</summary>
		AnimatorGraph& RefGraph() { return *m_upGraph; }

		/// <summary>単発のクリップを返す。種類が StateGraph のときは使わない</summary>
		const OneShotClip& GetOneShot() const { return m_oneShot; }

		/// <summary>単発のクリップを返す(エディターで書き換える)</summary>
		OneShotClip& RefOneShot() { return m_oneShot; }

		//--------------------------------------------------------------------------------------------
		// 参照の解決(アニメーターから呼ぶ)
		//--------------------------------------------------------------------------------------------

		/// <summary>
		/// アニメーションのハンドルを引き、ボーンレイヤーがモデルにあるか確かめる
		/// </summary>
		/// <param name="a_model">アニメーターが参照するモデル</param>
		void ResolveAnimations(const Resource::Model& a_model);

		/// <summary>アニメーションのハンドルから番号を書き戻す(保存の前に呼ぶ)</summary>
		/// <param name="a_model">アニメーターが参照するモデル</param>
		void SyncAnimationIDs(const Resource::Model& a_model);

		/// <summary>グラフの条件が指すパラメーターの番号を作り直す</summary>
		/// <param name="a_params">パラメーターの定義</param>
		void ResolveParamIndices(const std::vector<AnimatorParam>& a_params);

		/// <summary>パラメーターを消したとき、それを指す条件・重み・トリガーを外す</summary>
		/// <param name="a_paramHash">消したパラメーターのハッシュ</param>
		void RemoveParamReferences(UINT a_paramHash);

		/// <summary>パラメーターの名前を変えたとき、それを指す条件・重み・トリガーを付け替える</summary>
		/// <param name="a_oldHash">前のハッシュ</param>
		/// <param name="a_newHash">新しいハッシュ</param>
		void ReplaceParamReferences(UINT a_oldHash, UINT a_newHash);

		//--------------------------------------------------------------------------------------------
		// 保存
		//--------------------------------------------------------------------------------------------

		/// <summary>
		/// 保存・読み込み
		/// </summary>
		/// <param name="a_ar">保存先・読み込み元</param>
		void Archive(Persistence::Archive& a_ar);

	private:

		// レイヤーの名前
		std::string m_name = "Layer";

		// 参照しているモデル側に設定されたボーンレイヤーの名前(空なら全身)
		std::string m_boneMaskName = "";
		UINT m_boneMaskHash = 0;		// 保存しない。名前から作る

		// 重ね方と重み
		ELayerBlend m_blend = ELayerBlend::Override;
		float m_weight = 1.0f;
		UINT m_weightParamHash = 0;

		// 中身
		ELayerKind m_kind = ELayerKind::StateGraph;
		std::unique_ptr<AnimatorGraph> m_upGraph = nullptr;	// アニメーションごとのつながり、遷移を管理する
		OneShotClip m_oneShot = {};
	};
}
