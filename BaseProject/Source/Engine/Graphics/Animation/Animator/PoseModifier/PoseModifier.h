#pragma once
//==========================================================================================
// ポーズ処理(PoseModifier)
//
// クリップに由来しない、入力から計算する動き(狙う向きへの加算・腰のひねり・決まった構え)。
// アニメーターが列(std::vector<PoseModifier>)で持ち、レイヤーの合成の後に並び順に掛ける。
//
// ・設定は種類ごとの構造体を std::variant で持つ(データだけ。計算は PoseModifierApply)
// ・実行中の状態(バネの現在値など)は PoseModifierState としてインスタンスが持つ
// ・新しい種類は「設定・状態・計算・保存・編集欄」を足す。std::visit なので足し漏れはコンパイルエラーになる
// ・ノードは名前で保存し、読み込み時(Animator::ResolveReferences)に番号へ直す
// ・入力は設計図の入力の定義を名前のハッシュで指し、読み込み時(Animator::RebuildReferences)に番号へ直す。
//   入力の意味(何を書くか)は書く側が決めるので、ここにはゲームの言葉を持ち込まない
//==========================================================================================
#include <variant>
#include <functional>

#include "../AnimatorParam.h"
#include "AnimatorInput.h"

namespace Engine::Resource { class Model; }

namespace Engine::Graphics::Animation
{
	/// <summary>
	/// 加算の系統(保存値は番号なので、足すときは末尾へ)
	/// </summary>
	enum class EAdditiveChannel : uint8_t
	{
		Aim = 0,	// 狙う向きへの上半身の追従
		LagArm,		// 速度による腕の遅れ
		LagLeg,		// 速度による脚の遅れ
		AimArm,		// 空中だけ : 狙う向きへの腕の追従(上半身の Aim の代わりに腕だけで狙う)
		LagBody,	// 空中だけ : 速度による体全体の流れ(腰を支点に、進行方向の逆へ脚が流れる)
	};

	//===========================================
	// 狙い・遅れ・前のめりの加算
	//
	// 5つの系統が地上 ⇔ 空中の切り替え(airBlend)と前のめりの回転を共有しているので、1種類のまま持つ。
	// 回す向きはバインドポーズ基準(モデル空間の回転をボーン空間へ移して、今の local の前から掛ける)
	//
	// 使う入力 : 体の向き・狙う向き(どちらもワールドの回転)・速度・空中か・前のめりの段階
	//===========================================
	struct AdditivePoseSettings
	{
		// 加算するボーン1本
		struct Bone
		{
			std::string nodeName;									// 対象ノード名
			EAdditiveChannel channel = EAdditiveChannel::Aim;		// 系統
			float share = 1.0f;										// 系統の中での配分(合計 1 が目安)
			Math::Vector3 axisScale = { 1.0f, 1.0f, 1.0f };			// 遅れ・前のめり用 : 軸ごとの効き(符号で左右反転)

			int nodeIndex = -1;		// 読み込み時に解決する値(保存しない)

			/// <summary>保存・読み込み</summary>
			/// <param name="a_ar">保存先・読み込み元</param>
			void Archive(Persistence::Archive& a_ar);
		};

		std::vector<Bone> bones = {};

		// 使う入力
		AnimatorInputRef bodyRotationInput	= AnimatorInputRef("BodyRotation");	// Quaternion : 体(上半身)のワールドの向き
		AnimatorInputRef aimRotationInput	= AnimatorInputRef("AimRotation");	// Quaternion : 狙う向き(ワールド)
		AnimatorInputRef velocityInput		= AnimatorInputRef("Velocity");		// Vector3 : 遅れ・前のめりを駆動する速度(ワールド)
		AnimatorInputRef isAirInput			= AnimatorInputRef("IsAir");			// Bool : 空中用の系統へ切り替えるか
		AnimatorInputRef leanLevelInput		= AnimatorInputRef("LeanLevel");		// Float : 前のめりの段階(leanLevelDegs の番号)

		float masterWeight	= 1.0f;		// 全体の効き(0 で無効)
		float yawLimitDeg	= 60.0f;	// 上半身の可動域(左右)
		float pitchLimitDeg	= 35.0f;	// 上半身の可動域(上下)
		float followRate	= 12.0f;	// 狙いの追従の Slerp の速さ
		float lagStiffness	= 20.0f;	// 遅れのバネ定数
		float lagDamping	= 8.0f;		// 遅れの減衰
		float lagScale		= 0.02f;	// 速度 → 角度の係数(rad / (m/秒))
		float lagLimitDeg	= 25.0f;	// 遅れの最大角
		float lagArmScale	= 1.0f;		// LagArm の倍率
		float lagLegScale	= 0.7f;		// LagLeg の倍率
		float airBlendRate	= 6.0f;		// 地上 ⇔ 空中の切り替えの速さ(1秒あたり)
		std::vector<float> leanLevelDegs = { 20.0f, 40.0f, 85.0f };	// 前のめりの最大角(度)を段階ごとに。段階の入力で選ぶ
		float leanFullSpeed	= 3.0f;		// この水平速度(m/秒)で最大角に届く
		float leanStiffness	= 30.0f;	// 前のめりのバネ定数
		float leanDamping	= 11.0f;	// 前のめりの減衰

		/// <summary>保存・読み込み</summary>
		/// <param name="a_ar">保存先・読み込み元</param>
		void Archive(Persistence::Archive& a_ar);
	};

	//===========================================
	// 腰のひねり
	//
	// 体(上半身)の向きと脚の向きの差の分だけ、腰をモデル空間の Y 軸まわりにひねり、
	// 腰の直下の上半身の根元を同じだけ逆にひねって打ち消す。
	// 脚は地上では進む向きへ寄せ、空中では体の正面へ戻す
	//
	// 使う入力 : 体の向き・脚を向ける速度・空中か
	//===========================================
	struct LowerBodyTurnSettings
	{
		// 使う入力
		AnimatorInputRef bodyRotationInput	= AnimatorInputRef("BodyRotation");	// Quaternion : 体(上半身)のワールドの向き
		AnimatorInputRef moveVelocityInput	= AnimatorInputRef("MoveVelocity");	// Vector3 : 脚を向ける速度(ワールド)
		AnimatorInputRef isAirInput			= AnimatorInputRef("IsAir");			// Bool : 空中か(空中では脚を体の正面へ戻す)

		std::string pivotNodeName = "pelvis";		// ひねるノード(ここから下が脚として回る)
		std::string counterNodeName = "spine_01";	// 逆にひねって打ち消すノード(pivot の直下)
		float turnRate = 10.0f;						// 旋回の追従の強さ(1秒あたり)
		float minMoveSpeed = 0.1f;					// この水平の速さを超えたら進行方向とみなす

		// 読み込み時に解決する値(保存しない)
		int pivotNodeIndex = -1;
		int counterNodeIndex = -1;

		/// <summary>保存・読み込み</summary>
		/// <param name="a_ar">保存先・読み込み元</param>
		void Archive(Persistence::Archive& a_ar);
	};

	//===========================================
	// 決まった構え
	//
	// ノードごとに、今のポーズの関節の位置を中心に、モデル空間の回転とずらしを効きの分だけ掛ける。
	// 回す向きは今のポーズ基準(クリップで大きく曲がった骨でも見た目どおりに効く)
	//===========================================
	struct FixedPoseSettings
	{
		// 構えの1本
		struct Bone
		{
			std::string nodeName;			// 回すノード名
			Math::Vector3 rotationDeg = {};	// モデル空間の回転(度)。X → Y → Z の順に掛ける
			Math::Vector3 offset = {};		// 回した後にずらす量(モデル空間・m)

			int nodeIndex = -1;		// 読み込み時に解決する値(保存しない)

			/// <summary>保存・読み込み</summary>
			/// <param name="a_ar">保存先・読み込み元</param>
			void Archive(Persistence::Archive& a_ar);
		};

		std::vector<Bone> bones = {};
		float weight = 1.0f;			// 効き(0〜1)
		UINT weightParamHash = 0;		// 効きに掛ける Float パラメーター(0 なら固定の効きだけ)
		float blendRate = 4.0f;			// 効きを寄せる速さ(1秒あたり)。0 なら即座に

		/// <summary>保存・読み込み</summary>
		/// <param name="a_ar">保存先・読み込み元</param>
		void Archive(Persistence::Archive& a_ar);
	};

	// 設定の種類(並びが保存の番号になるので、足すときは末尾へ)
	using PoseModifierSettings = std::variant<AdditivePoseSettings, LowerBodyTurnSettings, FixedPoseSettings>;

	//===========================================
	// ポーズ処理1つ(設計図)
	//===========================================
	struct PoseModifier
	{
		std::string name = "";					// エディターの表示用
		bool isEnabled = true;					// 掛けるか
		PoseModifierSettings settings = {};		// 種類ごとの設定

		/// <summary>保存・読み込み(種類の番号と、その種類の設定)</summary>
		/// <param name="a_ar">保存先・読み込み元</param>
		void Archive(Persistence::Archive& a_ar);
	};

	//===========================================
	// 実行中の状態(インスタンスがポーズ処理ごとに持つ)
	//===========================================
	struct AdditivePoseState
	{
		// 必ず単位クォータニオンで始める(ゼロだとスケール 0 の行列になり、メッシュが原点に潰れる)
		Math::Quaternion currentAim = Math::Quaternion::Identity();	// 今の上半身の回転(補間後)
		Math::Vector3 lagAngle = {};				// 遅れのバネの現在値(ラジアン)
		Math::Vector3 lagVelocity = {};				// 遅れのバネの速度
		float airBlend = 0.0f;						// 0 : 地上用の系統 / 1 : 空中用の系統
		Math::Vector3 bodyLeanAngle = {};			// 前のめりのバネの現在値(ラジアン)
		Math::Vector3 bodyLeanVelocity = {};		// 前のめりのバネの速度
	};

	struct LowerBodyTurnState
	{
		float legYaw = 0.0f;			// 脚が向いているワールドの Yaw(ラジアン)
		bool isLegYawValid = false;		// legYaw を始めたか(最初は体の向きから)
	};

	struct FixedPoseState
	{
		float currentWeight = 0.0f;		// 今の効き
	};

	using PoseModifierState = std::variant<AdditivePoseState, LowerBodyTurnState, FixedPoseState>;

	/// <summary>種類の名前を返す(エディターの表示用)</summary>
	/// <param name="a_settings">設定</param>
	/// <returns>種類の名前</returns>
	const char* GetPoseModifierTypeName(const PoseModifierSettings& a_settings);

	/// <summary>設定の種類に合った、始めの状態を作る</summary>
	/// <param name="a_modifier">ポーズ処理</param>
	/// <returns>状態</returns>
	PoseModifierState CreatePoseModifierState(const PoseModifier& a_modifier);

	/// <summary>ノード名をモデルのノード番号へ直す(見つからないノードは -1 のまま、ログを出す)</summary>
	/// <param name="a_rModifier">ポーズ処理</param>
	/// <param name="a_model">参照モデル</param>
	void ResolvePoseModifierNodes(PoseModifier& a_rModifier, const Resource::Model& a_model);

	/// <summary>
	/// 設定が持つ入力の参照を1つずつ渡す(解決・付け替え・編集欄で使う)
	/// </summary>
	/// <param name="a_rModifier">ポーズ処理</param>
	/// <param name="a_func">(表示名, 期待する型, 参照) を受け取る関数</param>
	void ForEachPoseModifierInputRef(PoseModifier& a_rModifier, const std::function<void(const char*, EAnimatorInputType, AnimatorInputRef&)>& a_func);

	/// <summary>入力の参照を定義の番号へ直す(無い・型が違うものは無効のまま。型が違えばログを出す)</summary>
	/// <param name="a_rModifier">ポーズ処理</param>
	/// <param name="a_inputs">入力の定義</param>
	void ResolvePoseModifierInputs(PoseModifier& a_rModifier, const std::vector<AnimatorInputDef>& a_inputs);

	/// <summary>パラメーターを消したとき、それを指す効きのパラメーターを外す</summary>
	/// <param name="a_rModifier">ポーズ処理</param>
	/// <param name="a_paramHash">消したパラメーターのハッシュ</param>
	void RemovePoseModifierParamReferences(PoseModifier& a_rModifier, UINT a_paramHash);

	/// <summary>パラメーターの名前を変えたとき、それを指す効きのパラメーターを付け替える</summary>
	/// <param name="a_rModifier">ポーズ処理</param>
	/// <param name="a_oldHash">前のハッシュ</param>
	/// <param name="a_newHash">新しいハッシュ</param>
	void ReplacePoseModifierParamReferences(PoseModifier& a_rModifier, UINT a_oldHash, UINT a_newHash);
}
