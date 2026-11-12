#pragma once

#include "../Animator/AnimatorParam.h"

namespace Engine::Graphics::Animation
{
	class Animator;

	/// <summary>
	/// 遷移のブレンドで消えていくノード一つ分
	/// </summary>
	struct AnimationFade
	{
		uint32_t nodeID = 0;
		float clipTime = 0.0f;		// クリップの再生位置(消えるまで進める)

		// このステート自身が入ってくる途中で次へ遷移したときの入り初めの時間
		float transitionTime = 0.0f;
		float maxTransitionTime = 0.0f;
	};

	/// <summary>
	/// 実行時の各レイヤーの状態
	/// </summary>
	struct LayerState
	{
		uint32_t prevStateNode = 0;		// 前回のノード
		uint32_t currentStateNode = 0;	// 現在のノード
		float stateTime = 0.0f;			// 現在のノードに入ってからの経過時間

		float clipTime = 0.0f;			// 現在のアニメーションのクリップタイム

		// 遷移
		float maxTransitionTime = 0.0f;		// 次のステートへ遷移するための必要時間
		float transitionTime = 0.0f;		// 次のステートへ移行中の経過時間

		std::vector<AnimationFade> fades = {};		// 現在の遷移過程の情報 : 要素数0ならば遷移中ではない

		// ワールド状態 : 戦車挙動用など
		float rate = 0.0f;					// ワールドで向いている向きに対する依存度
		Math::Quaternion worldRot = {};		// レイヤー全体にかかるワールドで向いている向き
	};

	/// <summary>
	/// アニメータークラスから生成されるインスタンス
	/// 
	/// エンティティが使う際に発行されてエンティティごとの現在のデータを管理する
	/// コンポーネントには含めずにリソースとしてプールに入れて管理して
	/// そのハンドルをコンポーネントに持たせることで解決する。
	/// レイヤーごとに合成する処理もここで行うためバッファも持つ
	/// アニメーターから生成される
	/// </summary>
	class AnimatorInstance
	{
	public:

		AnimatorInstance() = default;
		~AnimatorInstance() = default;

		/// <summary>
		/// 初期化 : アニメーターアセット側で呼ばれるためシステム側で呼ぶ必要はない
		/// </summary>
		void Init();

		/// <summary>
		/// 解放処理 : 使わなくなったのなら必ず呼ぶ
		/// ハンドルの返却
		/// </summary>
		void Release(ECS::World& a_world);

		/// <summary>
		/// インスタンスごとにパラメータをセットさせる
		/// </summary>
		/// <returns>パラメーターバッファの参照</returns>
		ParamSet& IntentParam() { return m_param; }

		/// <summary>
		/// 設定されたパラメータからクリップ評価とレイヤーを合成する
		/// </summary>
		void Evaluation(float a_dt);

		/// <summary>
		/// スキニング用行列を作成
		/// </summary>
		void CalcSkeltonPoseMatrices();

		/// <summary>
		/// アニメーション描画コマンドを代わりに積む
		/// </summary>
		void SubmitDrawCmd(ECS::World& a_world);

	private:

		// 自身の元となったアセットハンドル
		Handle<Animator> m_animatorHandle = {};

		// パラメーター現在値
		ParamSet m_param = {};

		// アニメーターが持つ各レイヤーの状態
		std::vector<LayerState> m_layerStates = {};

		// モデルを構成する各ノードの姿勢データバッファ
		std::vector<Resource::NodePoseMatrix> m_accumulationBuffer;		// 最終ポーズの蓄積 下のハンドルで賄えるかも
		std::vector<Resource::NodePoseMatrix> m_layerBuffer;			// レイヤー評価用
		std::vector<Resource::NodePoseMatrix> m_blendBuffer;			// 遷移ブレンド用

		// ノード姿勢を階層構造に従って評価したボーンに対応する姿勢
		std::vector<Resource::BoneMatrix> m_localPoseMatrices;			// 最終的なローカル姿勢 下のバッファハンドルで賄えるかも

		// 最終結果を入れる描画用バッファへのハンドル
		Engine::RangeHandle<Engine::Resource::NodePoseMatrix> nodePoseHandle;
		Engine::RangeHandle<Engine::Resource::BoneMatrix> skeletonPoseHandle;
	};
}