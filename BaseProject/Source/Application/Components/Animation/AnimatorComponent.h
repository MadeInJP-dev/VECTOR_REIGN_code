#pragma once

#include "Engine/ECS/World/World.h"
#include "Engine/Resource/Manager/ResourceManager/ResourceManager.h"
#include "Engine/Resource/Manager/AssetDatabase/AssetDatabase.h"
#include "Engine/EditorField/EditorField.inl"

#include "NodePoseComponent.h"
#include "SkeletonPoseComponent.h"
#include "AnimatorInputComponent.h"
#include "Application/Components/Render/DynamicRaytracingComponent.h"
#include "Application/Components/Render/ModelComponent.h"
#include "Engine/Graphics/Animation/Animator/Animator.h"
#include "Engine/Graphics/Animation/Animator/AnimatorLayer/AnimatorGraph/AnimatorGraph.h"
#include "Engine/Graphics/Animation/AnimatorInstance/AnimatorInstance.h"

namespace Engine::Resource
{
	class AnimatorAsset;
}

namespace App::Component
{
	//----------------------------------------------------------------------------------
	// 遷移のブレンドで消えていくステート1つぶん
	//----------------------------------------------------------------------------------
	struct AnimatorFade
	{
		UINT  stateHash = 0;
		float clipTime = 0.0f;			// このクリップの再生位置(消えきるまで進める)

		// このステート自身が入ってくる途中で次へ遷移したときの、入り具合
		float transitionTime = 0.0f;
		float maxTransitionTime = 0.0f;
	};

	//----------------------------------------------------------------------------------
	// 遷移の進み具合(0〜1)。遷移時間が 0 なら入りきっている
	//----------------------------------------------------------------------------------
	inline float CalcTransitionRate(float a_transitionTime, float a_maxTransitionTime)
	{
		if (a_maxTransitionTime <= 0.0f) return 1.0f;
		return std::clamp(a_transitionTime / a_maxTransitionTime, 0.0f, 1.0f);
	}

	//==========================================================================================
	// AnimatorLayer
	//
	// アニメーター(設計図 = AnimatorAsset)1枚ぶんの実行中の状態。
	//
	// 【移行中】遷移とクリップは AnimatorInstance(AnimatorComponent::instanceHandle)へ移した。
	// ここで今も使うのは animatorGUID / animatorHandle / boneMaskHash だけで、
	// ステート・時間・フェード・instanceHandle は使っていない(旧アセットを消す計画の Step 9 で消す)。
	// 以下は移す前の説明。
	//
	// ・ステートの遷移は StateMachineCommitSystem、クリップの再生は AnimationSystem が進める。
	// ・遷移の矢印にブレンド時間があれば、消えていくステートを fades に積んでクロスフェードする。
	//   遷移の途中でまた遷移しても、積んだものを順に重ねるのでポーズは飛ばない。
	// ・再生するクリップ・速さ・ループ・加算ポーズの効きは、今のステートのノード
	//   (AnimatorAsset::GetStateNode(currentStateHash))から使う側がその都度引く。
	//   以前は AnimationStateSystem が毎フレーム AnimatorComponent へ写していたが、
	//   ノードを引けば分かる値の写しなので持たない。
	//==========================================================================================
	struct AnimatorLayer
	{
		// かけるボーンレイヤー(モデルの BoneMask を名前のハッシュで引く)。0 なら全身。
		// 上に重ねるレイヤー(UpperAnimatorComponent)だけが使う。基本レイヤーは常に全身
		UINT boneMaskHash = 0;

		// ---- 設計図(保存するのは GUID だけ) ----
		Core::GUID animatorGUID = {};
		Engine::Handle<Engine::Resource::AnimatorAsset> animatorHandle = {};

		// ---- ステート ----
		UINT  prevStateHash    = 0;		// 前回のステート
		UINT  currentStateHash = 0;		// 現在のステート
		float stateTime        = 0.0f;	// 現在のステートに入ってからの経過時間(秒)

		// ---- 遷移(ステートへ入ってくるブレンド) ----
		static constexpr uint32_t FADE_MAX = 3;

		float maxTransitionTime = 0.0f;	// 今のステートへ遷移するための必要時間
		float transitionTime = 0.0f;	// 今のステートへ遷移中の経過時間

		// 消えていくステート。古い順に並ぶ。0 個なら遷移中ではない
		std::array<AnimatorFade, FADE_MAX> fades = {};
		uint32_t fadeCount = 0;

		// ---- クリップ ----
		float clipTime = 0.0f;

		// ---- 遷移の条件に使うパラメータの実体 ----
		Engine::Handle<Engine::Resource::StateMachineInstance> instanceHandle = {};
	};

	//----------------------------------------------------------------------------------
	// レイヤー1枚ぶんのエディター表示(AnimatorComponent / UpperAnimatorComponent で共通)
	// a_isMasked : ボーンレイヤー(かける範囲)を選ばせるか
	//----------------------------------------------------------------------------------
	inline void EditAnimatorLayer(Engine::ECS::CompEditContext& a_context, const char* a_label, AnimatorLayer& a_layer, bool a_isMasked)
	{
		using namespace Engine;
		const auto& _services = *a_context.pWorld->RefEngineServices();

		Engine::EditorField::IDScope _idScope(a_label);
		Engine::EditorField::HelpText(a_label);

		// 設計図の選択
		Engine::EditorField::AssetField<Resource::AnimatorAsset>(
			_services,
			"Animator",
			a_layer.animatorGUID,
			a_layer.animatorHandle
		);

		// ボーンレイヤー : 自身のモデルが持つものから選ぶ
		if (a_isMasked)
		{
			const auto* _pModelComp = a_context.pWorld->RefData<ModelComponent>(a_context.entity);
			const auto* _pModel = _pModelComp ? _services.pResourceManager->Get(_pModelComp->handle) : nullptr;
			Engine::EditorField::ModelBoneMaskField("Bone Layer", _pModel, a_layer.boneMaskHash);
		}

	}

	//----------------------------------------------------------------------------------
	// 実行中のアニメーターの状態の表示(レイヤーごとの今のノードと時間)
	//----------------------------------------------------------------------------------
	inline void EditAnimatorInstanceState(Engine::ECS::CompEditContext& a_context, const Engine::Graphics::Animation::Animator* a_pAnimator, const Engine::Handle<Engine::Graphics::Animation::AnimatorInstance>& a_instanceHandle)
	{
		namespace Anim = Engine::Graphics::Animation;

		if (!a_pAnimator) return;
		const auto& _instancePool = a_context.pWorld->RefResource<Engine::Pool::ItemPool<Anim::AnimatorInstance>>();
		const Anim::AnimatorInstance* _pInstance = _instancePool.Get(a_instanceHandle);
		if (!_pInstance) return;

		for (size_t _i = 0; _i < _pInstance->GetLayerCount(); ++_i)
		{
			const Anim::AnimatorLayer* _pLayer = a_pAnimator->GetLayer(_i);
			const Anim::LayerState* _pState = _pInstance->GetLayerState(_i);
			if (!_pLayer || !_pState) continue;

			Engine::EditorField::IDScope _idScope(static_cast<int>(_i));
			const Anim::AnimatorNode* _pNode = _pInstance->GetCurrentNode(*a_pAnimator, _i);
			Engine::EditorField::Value(_pLayer->GetName().c_str(), "%s  (%.2f s / clip %.2f)", _pNode ? _pNode->name.c_str() : "-", _pState->stateTime, _pState->clipTime);
		}
	}

	//==========================================================================================
	// AnimatorComponent
	//
	// アニメーションするモデルのアニメーター。
	//
	// ・「アニメーションするモデル」の目印も兼ねる(静的な描画系は Exclude<AnimatorComponent> で外す)。
	//   そのため、ポーズの置き場とレイトレ用インスタンスは必須コンポーネントとして一緒に付ける。
	// ・上半身など一部だけ別のアニメーションを重ねるときは UpperAnimatorComponent を足す
	//==========================================================================================
	struct AnimatorComponent
	{
		// 基本レイヤー : 全身にかかる
		AnimatorLayer baseLayer = {};

		//------------------------------------------------------------------------------
		// 実行中の値(保存しない)
		//------------------------------------------------------------------------------

		// 実行中のデータ(ワールドの ItemPool<AnimatorInstance>)。Start で作り、Release で返す。
		// エンティティを写しても共有しないよう、Start で必ず作り直す
		Engine::Handle<Engine::Graphics::Animation::AnimatorInstance> instanceHandle = {};

		// 移行の間だけ : 旧アセットを変換したアニメーター(LegacyAnimatorCache が持つ)
		const Engine::Graphics::Animation::Animator* pAnimator = nullptr;
	};
}

namespace App::Component
{
	/// <summary>アニメーターのインスタンスを引く</summary>
	/// <param name="a_world">ワールド(インスタンスのプールを持つ)</param>
	/// <param name="a_comp">アニメーター</param>
	/// <returns>インスタンス。まだ作られていなければ nullptr</returns>
	inline const Engine::Graphics::Animation::AnimatorInstance* FindAnimatorInstance(const Engine::ECS::World& a_world, const AnimatorComponent& a_comp)
	{
		return a_world.GetResource<Engine::Pool::ItemPool<Engine::Graphics::Animation::AnimatorInstance>>().Get(a_comp.instanceHandle);
	}

	/// <summary>
	/// アニメーターが組んだノードのポーズ(local と、モデル空間の world)を引く
	/// </summary>
	/// <remarks>
	/// 読むシステムは ReadsResource&lt;ItemPool&lt;AnimatorInstance&gt;, RangePool&lt;NodePoseMatrix&gt;&gt; を宣言すること
	/// (書くのは AnimatorSystem。宣言しないと前のフレームの値を読むことがある)
	/// </remarks>
	/// <param name="a_world">ワールド</param>
	/// <param name="a_comp">アニメーター</param>
	/// <returns>モデルのノードと同じ並びのポーズ。インスタンスが無ければ空</returns>
	inline std::span<const Engine::Resource::NodePoseMatrix> GetAnimatorNodePose(const Engine::ECS::World& a_world, const AnimatorComponent& a_comp)
	{
		const auto* _pInstance = FindAnimatorInstance(a_world, a_comp);
		if (!_pInstance) return {};
		return a_world.GetResource<Engine::Pool::RangePool<Engine::Resource::NodePoseMatrix>>().GetRange(_pInstance->GetNodePoseHandle());
	}

	/// <summary>
	/// アニメーターが、有効な腰のひねり(LowerBodyTurn)を持つか
	/// </summary>
	/// <remarks>脚が進行方向を向く機体か。旋回(LockOnRotationSystem)が「常に狙い方向を向く」かどうかを決めるのに使う</remarks>
	/// <param name="a_comp">アニメーター</param>
	/// <returns>持っていれば true</returns>
	inline bool HasLowerBodyTurn(const AnimatorComponent& a_comp)
	{
		if (!a_comp.pAnimator) return false;
		for (const auto& _modifier : a_comp.pAnimator->GetPoseModifiers())
		{
			if (_modifier.isEnabled && std::holds_alternative<Engine::Graphics::Animation::LowerBodyTurnSettings>(_modifier.settings)) return true;
		}
		return false;
	}
}

template<>
struct Engine::ECS::ComponentTraits<App::Component::AnimatorComponent>
{
	// ポーズの置き場・レイトレ用インスタンスは実行中の値なので、プレハブに書かずに自動で付ける
	using Requires = Engine::ECS::RequireComponents<App::Component::NodePoseComponent, App::Component::SkeletonPoseComponent, App::Component::DynamicRaytracingComponent, App::Component::AnimatorInputComponent>;

	static void Archive(Engine::Persistence::Archive& a_ar, void* a_pData)
	{
		App::Component::AnimatorComponent& _comp = Engine::EditorField::RefValue<App::Component::AnimatorComponent>(a_pData);

		if (a_ar.BeginGroup("baseLayer"))
		{
			a_ar.Field("animatorGUID", _comp.baseLayer.animatorGUID);
			a_ar.EndGroup();
		}
	}

	static void Edit(CompEditContext& a_context)
	{
		App::Component::AnimatorComponent& _comp = Engine::EditorField::RefValue<App::Component::AnimatorComponent>(a_context.pData);

		// 基本レイヤーは全身にかかるので、ボーンレイヤーは選ばせない
		EditAnimatorLayer(a_context, "Base Layer", _comp.baseLayer, false);

		// 実行中のレイヤーごとの状態
		App::Component::EditAnimatorInstanceState(a_context, _comp.pAnimator, _comp.instanceHandle);
	}
};
