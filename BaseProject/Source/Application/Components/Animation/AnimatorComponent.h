#pragma once

#include "Engine/ECS/World/World.h"
#include "Engine/Resource/Manager/ResourceManager/ResourceManager.h"
#include "Engine/Resource/Manager/AssetDatabase/AssetDatabase.h"
#include "Engine/EditorField/EditorField.inl"

#include "AnimatorInputComponent.h"
#include "Application/Components/Render/DynamicRaytracingComponent.h"
#include "Application/Components/Render/ModelComponent.h"
#include "Engine/Graphics/Animation/Animator/Animator.h"
#include "Engine/Graphics/Animation/Animator/AnimatorLayer/AnimatorGraph/AnimatorGraph.h"
#include "Engine/Graphics/Animation/AnimatorInstance/AnimatorInstance.h"

namespace App::Component
{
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

	//----------------------------------------------------------------------------------
	// 今の入力の表示(アニメーターの入力の定義の名前と型で)
	//----------------------------------------------------------------------------------
	inline void EditAnimatorInputValues(Engine::ECS::CompEditContext& a_context, const Engine::Graphics::Animation::Animator* a_pAnimator)
	{
		namespace Anim = Engine::Graphics::Animation;

		if (!a_pAnimator || a_pAnimator->GetInputs().empty()) return;
		const auto* _pInputComp = a_context.pWorld->RefData<AnimatorInputComponent>(a_context.entity);
		if (!_pInputComp) return;

		Engine::EditorField::HelpText("Inputs");
		const auto& _inputs = a_pAnimator->GetInputs();
		for (size_t _i = 0; _i < _inputs.size() && _i < Anim::ANIMATOR_MAX_INPUTS; ++_i)
		{
			const Math::Vector4& _v = _pInputComp->input.values[_i];
			switch (_inputs[_i].type)
			{
			case Anim::EAnimatorInputType::Float:		Engine::EditorField::Value(_inputs[_i].name.c_str(), "%.3f", _v.x); break;
			case Anim::EAnimatorInputType::Bool:		Engine::EditorField::Value(_inputs[_i].name.c_str(), "%s", (_v.x != 0.0f) ? "true" : "false"); break;
			case Anim::EAnimatorInputType::Vector3:		Engine::EditorField::Value(_inputs[_i].name.c_str(), "(%.2f, %.2f, %.2f)", _v.x, _v.y, _v.z); break;
			case Anim::EAnimatorInputType::Quaternion:	Engine::EditorField::Value(_inputs[_i].name.c_str(), "(%.2f, %.2f, %.2f, %.2f)", _v.x, _v.y, _v.z, _v.w); break;
			}
		}
	}

	//==========================================================================================
	// AnimatorComponent
	//
	// アニメーションするモデルのアニメーター。
	//
	// ・設計図(Animator / .ojanim)を GUID で指す。レイヤー・ポーズ処理・パラメーターは全部設計図が持つ
	// ・「アニメーションするモデル」の目印も兼ねる(静的な描画系は Exclude<AnimatorComponent> で外す)。
	//   そのため、入力とレイトレ用インスタンスは必須コンポーネントとして一緒に付ける
	// ・ポーズ(ノードの local / world・ボーン行列)はインスタンスが持つ。読むときは GetAnimatorNodePose
	//==========================================================================================
	struct AnimatorComponent
	{
		// 設計図(保存するのは GUID だけ。保存キーは baseLayer.animatorGUID で、保存済みのデータと合わせてある)
		Core::GUID animatorGUID = {};
		Engine::Handle<Engine::Graphics::Animation::Animator> animatorHandle = {};

		//------------------------------------------------------------------------------
		// 実行中の値(保存しない)
		//------------------------------------------------------------------------------

		// 実行中のデータ(ワールドの ItemPool<AnimatorInstance>)。Start で作り、Release で返す。
		// エンティティを写しても共有しないよう、Start で必ず作り直す
		Engine::Handle<Engine::Graphics::Animation::AnimatorInstance> instanceHandle = {};

		// 使っている設計図(インスタンスを作ったときのもの)。
		// 設計図が無い・読めない・モデルが違うときは空のアニメーター(バインドポーズで描く)を指す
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
	/// 設計図の無いエンティティに使う、空のアニメーター(レイヤーもポーズ処理も持たない)
	/// </summary>
	/// <remarks>
	/// インスタンスはバインドポーズのまま world とボーン行列を組むので、
	/// 設計図の無いエンティティもほかと同じくインスタンス経由で描ける。読むだけなので共有してよい
	/// </remarks>
	/// <returns>空のアニメーター</returns>
	inline const Engine::Graphics::Animation::Animator& GetBindPoseAnimator()
	{
		static const Engine::Graphics::Animation::Animator s_animator;
		return s_animator;
	}

	/// <summary>
	/// 動かすアニメーターを選ぶ : 指している設計図。無い・読めない・モデルが違うときは空のアニメーター
	/// </summary>
	/// <param name="a_resourceManager">リソースマネージャー(設計図の実体を引く)</param>
	/// <param name="a_comp">アニメーター</param>
	/// <param name="a_modelGUID">エンティティのモデルの GUID(設計図はモデル依存なので、違うモデルでは動かさない)</param>
	/// <param name="a_pIsModelMismatch">モデルが違って外したときに true を書く(nullptr 可)</param>
	/// <returns>使うアニメーター</returns>
	inline const Engine::Graphics::Animation::Animator& SelectAnimator(
		const Engine::Resource::ResourceManager& a_resourceManager,
		const AnimatorComponent& a_comp,
		const Core::GUID& a_modelGUID,
		bool* a_pIsModelMismatch = nullptr)
	{
		if (a_pIsModelMismatch) *a_pIsModelMismatch = false;

		const auto* _pAnimator = a_resourceManager.Get(a_comp.animatorHandle);
		if (!_pAnimator) return GetBindPoseAnimator();

		if (!(_pAnimator->GetModelGUID() == a_modelGUID))
		{
			if (a_pIsModelMismatch) *a_pIsModelMismatch = true;
			return GetBindPoseAnimator();
		}
		return *_pAnimator;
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
	// 入力・レイトレ用インスタンスは実行中の値なので、プレハブに書かずに自動で付ける
	using Requires = Engine::ECS::RequireComponents<App::Component::DynamicRaytracingComponent, App::Component::AnimatorInputComponent>;

	static void Archive(Engine::Persistence::Archive& a_ar, void* a_pData)
	{
		App::Component::AnimatorComponent& _comp = Engine::EditorField::RefValue<App::Component::AnimatorComponent>(a_pData);

		if (a_ar.BeginGroup("baseLayer"))
		{
			a_ar.Field("animatorGUID", _comp.animatorGUID);
			a_ar.EndGroup();
		}
	}

	static void Edit(CompEditContext& a_context)
	{
		App::Component::AnimatorComponent& _comp = Engine::EditorField::RefValue<App::Component::AnimatorComponent>(a_context.pData);

		const auto& _services = *a_context.pWorld->RefEngineServices();

		// 設計図の選択。変えたら AnimatorSystem_Rebuild がインスタンスを作り直す
		Engine::EditorField::AssetField<Engine::Graphics::Animation::Animator>(_services, "Animator", _comp.animatorGUID, _comp.animatorHandle);

		// 実行中のレイヤーごとの状態
		App::Component::EditAnimatorInstanceState(a_context, _comp.pAnimator, _comp.instanceHandle);

		// 今の入力(アニメーターの入力の定義の名前で)
		App::Component::EditAnimatorInputValues(a_context, _comp.pAnimator);
	}
};
