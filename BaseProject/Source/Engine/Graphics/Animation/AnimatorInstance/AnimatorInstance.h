#pragma once

#include "../Animator/AnimatorParam.h"
#include "../BlendBuffer/AnimationBlendBuffer.h"
#include "../Animator/PoseModifier/PoseModifier.h"
#include "../Animator/PoseModifier/AnimatorInput.h"

namespace Engine::Resource
{
	class Model;
	class ResourceManager;
	struct AnimationData;
}

namespace Engine::Graphics::Animation
{
	class Animator;
	struct AnimatorNode;

	/// <summary>
	/// 遷移のブレンドで消えていくノード一つ分
	/// </summary>
	struct AnimationFade
	{
		uint32_t nodeIndex = ANIMATOR_INVALID_INDEX;	// グラフの中のノードの番号
		float clipTime = 0.0f;		// クリップの再生位置(消えるまで進める)

		// このステート自身が入ってくる途中で次へ遷移したときの入り具合
		float transitionTime = 0.0f;
		float maxTransitionTime = 0.0f;
	};

	/// <summary>
	/// 単発レイヤーの再生の状態
	/// </summary>
	struct OneShotState
	{
		bool isPlaying = false;		// 再生中か
		float clipTime = 0.0f;		// クリップの再生位置
		float fadeInRate = 0.0f;	// 入りの進み具合(0〜1)
		float weight = 0.0f;		// 今の効き(入りと終わりのフェードを掛けた値)
	};

	/// <summary>
	/// 実行時の各レイヤーの状態
	/// </summary>
	/// <remarks>
	/// 毎フレーム ECS から来る値(機体のワールドの向きなど)はここに置かず AnimatorInput へ、
	/// 作り手が決める値はレイヤーの設定(AnimatorLayer)へ置く
	/// </remarks>
	struct LayerState
	{
		// 消えていくノードを重ねる上限。積みきれないときは一番古いものを捨てる
		static constexpr uint32_t FADE_MAX = 3;

		uint32_t prevNodeIndex = ANIMATOR_INVALID_INDEX;		// 前回のノード
		uint32_t currentNodeIndex = ANIMATOR_INVALID_INDEX;		// 現在のノード

		float stateTime = 0.0f;		// 現在のノードに入ってからの経過時間(秒)
		float clipTime = 0.0f;		// 現在のアニメーションの再生位置(ループで頭へ戻る)
		float playedLength = 0.0f;	// 現在のノードに入ってからの再生量(ループしても戻らない。終了時間の判定に使う)

		// 遷移
		float maxTransitionTime = 0.0f;		// 今のノードへ入りきるまでの時間
		float transitionTime = 0.0f;		// 今のノードへ入り始めてからの時間

		// 消えていくノード。古い順に並ぶ。0 個なら遷移中ではない
		std::array<AnimationFade, FADE_MAX> fades = {};
		uint32_t fadeCount = 0;

		// 単発レイヤーのとき
		OneShotState oneShot = {};
	};

	/// <summary>
	/// 1フレーム進めるのに要るもの(呼ぶ側がハンドルから引いて渡す)
	/// </summary>
	struct AnimatorUpdateContext
	{
		const Animator* pAnimator = nullptr;							// 設計図
		const Resource::Model* pModel = nullptr;						// エンティティのモデル(設計図と同じモデル)
		const Resource::ResourceManager* pResourceManager = nullptr;	// クリップを引く
		float dt = 0.0f;												// 経過時間(秒)。0 のときは状態を進めず、ポーズだけ作る

		// ポーズ処理(加算・腰のひねり・構え)に渡す入力。無ければポーズ処理は掛けない
		const AnimatorInput* pInput = nullptr;

		// ポーズ処理の列を掛けるか。
		// 移行の間は false にして、旧システム(加算・腰のひねり・構え)を後ろで掛ける
		bool isApplyPoseModifiers = true;

		// world とボーン行列まで作るか。
		// 移行の間は false にして local までを作り、旧システム(CalcNode・Skinning)を後ろで掛ける
		bool isBuildPose = true;
	};

	//===========================================
	// アニメーターから生成されるインスタンス
	//
	// エンティティが使う際に発行されてエンティティごとの現在のデータを管理する。
	// コンポーネントには含めずにリソースとしてプールに入れて管理し、
	// そのハンドルをコンポーネントに持たせる。
	// レイヤーごとに合成する処理もここで行うためバッファも持つ。
	//
	// ・設計図・モデル・出力先は引数で受け取り、ワールドもリソースマネージャーの持ち主も知らない
	// ・出力は今のプール(ノードポーズ・ボーン行列)の自分の範囲。描画は範囲のハンドルを引いて積む
	// ・Init / Release はメインスレッド(プールを伸ばす)、Update はワーカーから呼んでよい
	//   (1体のインスタンスに触るワーカーは1つだけ。ハンドルを2体で共有しないこと)
	//===========================================
	class AnimatorInstance
	{
	public:

		AnimatorInstance() = default;
		~AnimatorInstance() = default;

		//--------------------------------------------------------------------------------------------
		// 生成・破棄(メインスレッド)
		//--------------------------------------------------------------------------------------------

		/// <summary>
		/// 作る・作り直す。出力先の範囲を確保し直し、バッファをノード数ぶん用意し、
		/// パラメーターを既定値に、各レイヤーを開始ノードに戻す
		/// </summary>
		/// <remarks>
		/// プールを伸ばすのでメインスレッドから呼ぶ。設計図の構成が変わったら(IsStale)呼び直す
		/// </remarks>
		/// <param name="a_animator">設計図</param>
		/// <param name="a_model">エンティティのモデル</param>
		/// <param name="a_rNodePosePool">ノードポーズのプール</param>
		/// <param name="a_rBonePool">ボーン行列のプール</param>
		void Init(
			const Animator& a_animator,
			const Resource::Model& a_model,
			Pool::RangePool<Resource::NodePoseMatrix>& a_rNodePosePool,
			Pool::RangePool<Resource::BoneMatrix>& a_rBonePool);

		/// <summary>
		/// 出力先の範囲を返し、中身を空にする。ItemPool から消す前に必ず呼ぶ
		/// </summary>
		/// <param name="a_rNodePosePool">ノードポーズのプール</param>
		/// <param name="a_rBonePool">ボーン行列のプール</param>
		void Release(
			Pool::RangePool<Resource::NodePoseMatrix>& a_rNodePosePool,
			Pool::RangePool<Resource::BoneMatrix>& a_rBonePool);

		/// <summary>設計図の構成が作った時から変わっていて、Init で作り直す必要があるか</summary>
		/// <param name="a_animator">設計図</param>
		/// <returns>作り直しが要れば true(まだ作っていないときも true)</returns>
		bool IsStale(const Animator& a_animator) const;

		//--------------------------------------------------------------------------------------------
		// 更新(ワーカー可)
		//--------------------------------------------------------------------------------------------

		/// <summary>
		/// 1フレーム進める : ステート遷移 → レイヤーの評価と合成 → 再生位置を進める → world → ボーン行列
		/// </summary>
		/// <remarks>
		/// 状態(遷移・再生位置)を進めるのは dt &gt; 0 のときだけ。ポーズは毎回作る。
		/// 作り直しが要る(IsStale)ときは何もしない(ワーカーではプールを伸ばせないため)
		/// </remarks>
		/// <param name="a_ctx">設計図・モデル・リソースの持ち主・経過時間</param>
		/// <param name="a_nodePose">出力先 : 自分のノードポーズの範囲</param>
		/// <param name="a_bones">出力先 : 自分のボーン行列の範囲</param>
		void Update(const AnimatorUpdateContext& a_ctx, std::span<Resource::NodePoseMatrix> a_nodePose, std::span<Resource::BoneMatrix> a_bones);

		//--------------------------------------------------------------------------------------------
		// パラメーター
		//--------------------------------------------------------------------------------------------

		/// <summary>パラメーターの値を返す(遷移の前、PreUpdate で書く)</summary>
		ParamSet& RefParam() { return m_param; }

		/// <summary>パラメーターの値を返す</summary>
		const ParamSet& GetParam() const { return m_param; }

		//--------------------------------------------------------------------------------------------
		// 取得
		//--------------------------------------------------------------------------------------------

		/// <summary>レイヤーの数を返す</summary>
		size_t GetLayerCount() const { return m_layerStates.size(); }

		/// <summary>レイヤーの状態を返す(エディターの表示用)</summary>
		/// <param name="a_layerIndex">レイヤーの番号</param>
		/// <returns>状態。範囲外なら nullptr</returns>
		const LayerState* GetLayerState(size_t a_layerIndex) const;

		/// <summary>レイヤーの今のノードの番号を返す</summary>
		/// <param name="a_layerIndex">レイヤーの番号</param>
		/// <returns>番号。範囲外や単発レイヤーなら ANIMATOR_INVALID_INDEX</returns>
		uint32_t GetCurrentNodeIndex(size_t a_layerIndex) const;

		/// <summary>レイヤーの今のノードを返す(速度・加算の効きなどを見る)</summary>
		/// <param name="a_animator">設計図</param>
		/// <param name="a_layerIndex">レイヤーの番号</param>
		/// <returns>ノード。無ければ nullptr</returns>
		const AnimatorNode* GetCurrentNode(const Animator& a_animator, size_t a_layerIndex) const;

		/// <summary>レイヤーが今そのステートにいるか</summary>
		/// <param name="a_animator">設計図</param>
		/// <param name="a_layerIndex">レイヤーの番号</param>
		/// <param name="a_nodeNameHash">ノード名のハッシュ</param>
		/// <returns>いれば true</returns>
		bool IsInState(const Animator& a_animator, size_t a_layerIndex, UINT a_nodeNameHash) const;

		/// <summary>
		/// ステートごとの加算の効き(ノードの additiveWeight)を、遷移中は消えていくノードと入り具合で混ぜて返す
		/// </summary>
		/// <param name="a_animator">設計図</param>
		/// <param name="a_layerIndex">レイヤーの番号(ふつうは基本レイヤーの 0)</param>
		/// <returns>効き。引けるノードが無ければ 1(効かせきる)</returns>
		float CalcAdditiveWeight(const Animator& a_animator, size_t a_layerIndex) const;

		/// <summary>作った時点の設計図の構成の版数を返す</summary>
		uint32_t GetStructureVersion() const { return m_structureVersion; }

		/// <summary>出力先のノードポーズの範囲を返す(追従・描画・レイトレが読む)</summary>
		const RangeHandle<Resource::NodePoseMatrix>& GetNodePoseHandle() const { return m_nodePoseHandle; }

		/// <summary>出力先のボーン行列の範囲を返す(スキニングが読む)</summary>
		const RangeHandle<Resource::BoneMatrix>& GetSkeletonPoseHandle() const { return m_skeletonPoseHandle; }

	private:

		//--------------------------------------------------------------------------------------------
		// 更新の段
		//--------------------------------------------------------------------------------------------

		/// <summary>全レイヤーのステート遷移と、単発レイヤーのきっかけを見る</summary>
		/// <param name="a_ctx">更新に要るもの</param>
		void AdvanceStates(const AnimatorUpdateContext& a_ctx);

		/// <summary>レイヤーを並び順に評価して、ノードポーズの local へ合成する</summary>
		/// <param name="a_ctx">更新に要るもの</param>
		/// <param name="a_nodePose">出力先のノードポーズ</param>
		void EvaluateLayers(const AnimatorUpdateContext& a_ctx, std::span<Resource::NodePoseMatrix> a_nodePose);

		/// <summary>再生位置・遷移・単発の効きを進める</summary>
		/// <param name="a_ctx">更新に要るもの</param>
		void AdvanceTimes(const AnimatorUpdateContext& a_ctx);

		/// <summary>local を親から順に掛けて world を組む(モデル空間)</summary>
		/// <param name="a_model">モデル</param>
		/// <param name="a_nodePose">ノードポーズ</param>
		void BuildWorld(const Resource::Model& a_model, std::span<Resource::NodePoseMatrix> a_nodePose) const;

		/// <summary>world とバインドの逆行列からボーン行列を作る</summary>
		/// <param name="a_model">モデル</param>
		/// <param name="a_nodePose">ノードポーズ</param>
		/// <param name="a_bones">出力先のボーン行列</param>
		void BuildBones(const Resource::Model& a_model, std::span<const Resource::NodePoseMatrix> a_nodePose, std::span<Resource::BoneMatrix> a_bones) const;

		//--------------------------------------------------------------------------------------------
		// 補助
		//--------------------------------------------------------------------------------------------

		/// <summary>
		/// 今のノードを消えていく側へ積み、次のノードへ入るブレンドを始める(今のノードを書き換える前に呼ぶ)
		/// </summary>
		/// <param name="a_rState">レイヤーの状態</param>
		/// <param name="a_blendDuration">入りきるまでの時間(秒)。0 以下ならブレンドしない</param>
		static void BeginTransition(LayerState& a_rState, float a_blendDuration);

		/// <summary>レイヤーの重み(固定値 × 重みのパラメーター)を返す</summary>
		/// <param name="a_animator">設計図</param>
		/// <param name="a_layerIndex">レイヤーの番号</param>
		/// <returns>0〜1</returns>
		float CalcLayerWeight(const Animator& a_animator, size_t a_layerIndex) const;

	private:

		//-------------------------------------------
		// 状態
		//-------------------------------------------

		// パラメーター現在値
		ParamSet m_param = {};

		// アニメーターが持つ各レイヤーの状態(設計図のレイヤーと同じ並び)
		std::vector<LayerState> m_layerStates = {};

		// ポーズ処理ごとの状態(設計図のポーズ処理の列と同じ並び)
		std::vector<PoseModifierState> m_modifierStates = {};

		// 作った時点の設計図の構成の版数
		uint32_t m_structureVersion = 0;
		bool m_isInitialized = false;

		//-------------------------------------------
		// 合成の作業用バッファ(Init でノード数ぶん確保し、毎フレームは確保しない)
		//-------------------------------------------

		BlendBuffer m_blendBuffer;									// 1レイヤーぶんのクリップと遷移のブレンド
		std::vector<Math::Matrix> m_additiveReference = {};			// 加算レイヤーの基準のポーズ(クリップの最初のフレーム)

		//-------------------------------------------
		// 出力先(最終結果はここへ直接書く)
		//-------------------------------------------

		RangeHandle<Resource::NodePoseMatrix> m_nodePoseHandle = {};
		RangeHandle<Resource::BoneMatrix> m_skeletonPoseHandle = {};
	};
}
