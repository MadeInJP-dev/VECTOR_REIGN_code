#include "AnimatorShadowCompareSystem.h"

#include "Engine/ECS/World/World.h"
#include "Engine/Resource/Manager/ResourceManager/ResourceManager.h"
#include "Engine/Resource/Data/AnimatorAsset/AnimatorAsset.h"
#include "Engine/Graphics/Animation/AnimatorInstance/AnimatorInstance.h"
#include "Engine/Graphics/Animation/Animator/PoseModifier/PoseModifierApply.h"

#include "Application/Components/Render/ModelComponent.h"
#include "Application/Components/Animation/AnimatorComponent.h"
#include "Application/Components/Animation/AnimatorInputComponent.h"
#include "Application/Components/Animation/NodePoseComponent.h"
#include "Application/Components/Animation/AdditivePoseComponent.h"
#include "Application/Components/Animation/LowerBodyTurnComponent.h"
#include "Application/Components/Animation/StancePoseComponent.h"

namespace App::System
{
	namespace
	{
		namespace Anim = Engine::Graphics::Animation;

		// これより大きい差を「違う」とみなす(同じ式なので本来は一致する)
		constexpr float DIFF_EPSILON = 1.0e-4f;

		// 1体ぶんで出す「違う」のログの上限(毎フレーム出ると読めないので)
		constexpr uint32_t DIFF_LOG_MAX = 10;

		// 比べた結果を知らせる間隔(比べたフレーム数)
		constexpr uint32_t SUMMARY_INTERVAL = 600;

		// 1体ぶんの影の状態
		struct ShadowData
		{
			std::vector<Anim::PoseModifier> modifiers = {};
			std::vector<Anim::PoseModifierState> states = {};
			std::vector<Engine::Resource::NodePoseMatrix> pose = {};
			std::vector<Engine::Resource::NodePoseMatrix> capturedPose = {};	// 掛ける前(ポーズ処理が動かした量を見る)
			bool isBuilt = false;
			bool isCaptured = false;
			bool hasStance = false;
			uint32_t diffLogCount = 0;
			uint32_t comparedFrames = 0;
			float maxDiff = 0.0f;
			float maxEffect = 0.0f;		// ポーズ処理がポーズを動かした量の最大(0 なら空振り)
		};

		using ShadowStore = std::unordered_map<const Engine::ECS::World*, std::unordered_map<Engine::ECS::Entity, ShadowData>>;

		/// <summary>ワールドとエンティティごとの影の状態(メインスレッドだけで触る)</summary>
		/// <returns>置き場</returns>
		ShadowStore& RefShadowStore()
		{
			static ShadowStore s_store;
			return s_store;
		}

		/// <summary>比べるか(Debug は常に、Release は環境変数があるときだけ)</summary>
		/// <returns>比べるなら true</returns>
		bool IsShadowEnabled()
		{
#if defined(_DEBUG)
			return true;
#else
			static const bool s_isEnabled = []
				{
					char _buf[8] = {};
					return GetEnvironmentVariableA("VR_ANIMATOR_SHADOW", _buf, sizeof(_buf)) > 0;
				}();
			return s_isEnabled;
#endif
		}

		/// <summary>名前のハッシュからノード名を引く</summary>
		/// <param name="a_model">モデル</param>
		/// <param name="a_hash">ノード名のハッシュ</param>
		/// <returns>ノード名。無ければ空</returns>
		std::string FindNodeName(const Engine::Resource::Model& a_model, UINT a_hash)
		{
			for (const auto& _node : a_model.GetOriginalNodeVec())
			{
				if (_node.nodeNameHash == a_hash) return _node.name;
			}
			return {};
		}

		/// <summary>旧の構えのコンポーネントから、同じ設定の構えを作る</summary>
		/// <param name="a_comp">旧コンポーネント</param>
		/// <param name="a_model">モデル</param>
		/// <returns>設定</returns>
		Anim::FixedPoseSettings MakeFixedPose(const Component::StancePoseComponent& a_comp, const Engine::Resource::Model& a_model)
		{
			Anim::FixedPoseSettings _settings;
			_settings.weight = a_comp.weight;
			_settings.blendRate = a_comp.blendRate;
			for (uint32_t _i = 0; _i < a_comp.GetActiveBoneCount(); ++_i)
			{
				Anim::FixedPoseSettings::Bone _bone;
				_bone.nodeName = FindNodeName(a_model, a_comp.boneArray[_i].nodeHash);
				_bone.rotationDeg = Math::Vector3(a_comp.boneArray[_i].rotationDeg);
				_bone.offset = Math::Vector3(a_comp.boneArray[_i].offset);
				_settings.bones.push_back(_bone);
			}
			return _settings;
		}

		/// <summary>旧の加算のコンポーネントと旧アセットのボーン定義から、同じ設定の加算を作る</summary>
		/// <param name="a_comp">旧コンポーネント</param>
		/// <param name="a_legacy">旧アセット(加算のボーン定義を持つ)</param>
		/// <returns>設定</returns>
		Anim::AdditivePoseSettings MakeAdditivePose(const Component::AdditivePoseComponent& a_comp, const Engine::Resource::AnimatorAsset& a_legacy)
		{
			Anim::AdditivePoseSettings _settings;
			for (const auto& _def : a_legacy.GetAdditiveBones())
			{
				Anim::AdditivePoseSettings::Bone _bone;
				_bone.nodeName = _def.nodeName;
				_bone.channel = static_cast<Anim::EAdditiveChannel>(static_cast<uint8_t>(_def.channel));
				_bone.share = _def.share;
				_bone.axisScale = Math::Vector3(_def.axisScale);
				_settings.bones.push_back(_bone);
			}
			_settings.masterWeight = a_comp.masterWeight;
			_settings.yawLimitDeg = a_comp.yawLimitDeg;
			_settings.pitchLimitDeg = a_comp.pitchLimitDeg;
			_settings.followRate = a_comp.followRate;
			_settings.lagStiffness = a_comp.lagStiffness;
			_settings.lagDamping = a_comp.lagDamping;
			_settings.lagScale = a_comp.lagScale;
			_settings.lagLimitDeg = a_comp.lagLimitDeg;
			_settings.lagArmScale = a_comp.lagArmScale;
			_settings.lagLegScale = a_comp.lagLegScale;
			_settings.airBlendRate = a_comp.airBlendRate;
			_settings.leanNormalDeg = a_comp.leanNormalDeg;
			_settings.leanBoostDeg = a_comp.leanBoostDeg;
			_settings.leanDashDeg = a_comp.leanDashDeg;
			_settings.leanFullSpeed = a_comp.leanFullSpeed;
			_settings.leanStiffness = a_comp.leanStiffness;
			_settings.leanDamping = a_comp.leanDamping;
			return _settings;
		}

		/// <summary>
		/// 旧コンポーネントから、同じ設定のポーズ処理の列を作る(旧システムと同じ並び : 加算 → 腰 → 構え)
		/// </summary>
		/// <param name="a_ctx">システムの文脈</param>
		/// <param name="a_entity">エンティティ</param>
		/// <param name="a_animComp">アニメーター(旧アセットのハンドル)</param>
		/// <param name="a_model">モデル</param>
		/// <param name="a_rData">書き込み先</param>
		void BuildShadowModifiers(const Engine::ECS::SystemContext& a_ctx, Engine::ECS::Entity a_entity, const Component::AnimatorComponent& a_animComp, const Engine::Resource::Model& a_model, ShadowData& a_rData)
		{
			auto& _world = *a_ctx.pWorld;

			if (const auto* _pAdd = _world.RefData<Component::AdditivePoseComponent>(a_entity))
			{
				const auto* _pLegacy = a_ctx.pServices->pResourceManager->Get(a_animComp.baseLayer.animatorHandle);
				if (_pLegacy && !_pLegacy->GetAdditiveBones().empty())
				{
					Anim::PoseModifier _modifier;
					_modifier.name = "AdditivePose";
					_modifier.settings = MakeAdditivePose(*_pAdd, *_pLegacy);
					a_rData.modifiers.push_back(std::move(_modifier));
				}
			}

			if (const auto* _pTurn = _world.RefData<Component::LowerBodyTurnComponent>(a_entity))
			{
				Anim::LowerBodyTurnSettings _settings;
				_settings.pivotNodeName = FindNodeName(a_model, _pTurn->pivotNodeHash);
				_settings.counterNodeName = FindNodeName(a_model, _pTurn->counterNodeHash);
				_settings.turnRate = _pTurn->turnRate;
				_settings.minMoveSpeed = _pTurn->minMoveSpeed;

				Anim::PoseModifier _modifier;
				_modifier.name = "LowerBodyTurn";
				_modifier.settings = std::move(_settings);
				a_rData.modifiers.push_back(std::move(_modifier));
			}

			if (const auto* _pStance = _world.RefData<Component::StancePoseComponent>(a_entity))
			{
				Anim::PoseModifier _modifier;
				_modifier.name = "FixedPose";
				_modifier.settings = MakeFixedPose(*_pStance, a_model);
				a_rData.modifiers.push_back(std::move(_modifier));
				a_rData.hasStance = true;
			}

			for (auto& _modifier : a_rData.modifiers)
			{
				Anim::ResolvePoseModifierNodes(_modifier, a_model);
				a_rData.states.push_back(Anim::CreatePoseModifierState(_modifier));
			}
			a_rData.isBuilt = true;
		}

		/// <summary>2つのポーズのローカルを比べ、いちばん大きい差とそのノードを返す</summary>
		/// <param name="a_actual">旧システムが掛け終わったポーズ</param>
		/// <param name="a_shadow">影で掛けたポーズ</param>
		/// <param name="a_rWorstNode">いちばん違ったノードの番号(差が無ければ -1)</param>
		/// <returns>いちばん大きい差</returns>
		float ComparePose(std::span<const Engine::Resource::NodePoseMatrix> a_actual, std::span<const Engine::Resource::NodePoseMatrix> a_shadow, int& a_rWorstNode)
		{
			float _max = 0.0f;
			a_rWorstNode = -1;
			const size_t _count = (std::min)(a_actual.size(), a_shadow.size());
			for (size_t _n = 0; _n < _count; ++_n)
			{
				const Math::Matrix& _a = a_actual[_n].local;
				const Math::Matrix& _b = a_shadow[_n].local;
				for (int _r = 0; _r < 4; ++_r)
				{
					for (int _c = 0; _c < 4; ++_c)
					{
						const float _diff = std::abs(_a.m[_r][_c] - _b.m[_r][_c]);
						if (_diff > _max)
						{
							_max = _diff;
							a_rWorstNode = static_cast<int>(_n);
						}
					}
				}
			}
			return _max;
		}
	}

	void AnimatorShadowCompareSystem::Init(Engine::ECS::World& a_world)
	{
		using InstancePool = Engine::Pool::ItemPool<Anim::AnimatorInstance>;
		using NodePosePool = Engine::Pool::RangePool<Engine::Resource::NodePoseMatrix>;

		//--------------------------------------------------------------------------------------
		// 1. レイヤーまで合成したポーズを写す(旧の加算が掛かる前)
		//--------------------------------------------------------------------------------------
		a_world.ActiveTask<const Component::ModelComponent, const Component::AnimatorComponent, const Component::NodePoseComponent>(
			Engine::ECS::ESystemPhase::Animation,
			"AnimatorShadowCapture",
			[](
				Engine::ECS::Chunk* a_pChunk,
				uint32_t a_count,
				const Engine::ECS::SystemContext& a_ctx,
				const Component::ModelComponent* a_modelArray,
				const Component::AnimatorComponent* a_animatorArray,
				const Component::NodePoseComponent* a_nodePoseArray
			)
			{
				if (!IsShadowEnabled() || a_ctx.dt <= 0.0f) return;

				auto& _store = RefShadowStore()[a_ctx.pWorld];
				const auto& _nodePosePool = a_ctx.pWorld->GetResource<NodePosePool>();

				for (uint32_t _i = 0; _i < a_count; ++_i)
				{
					const Component::AnimatorComponent& _animComp = a_animatorArray[_i];
					if (!_animComp.pAnimator) continue;

					const auto* _pModel = a_ctx.pServices->pResourceManager->Get(a_modelArray[_i].handle);
					if (!_pModel) continue;

					const Engine::ECS::Entity _entity = a_pChunk->entityData[_i];
					ShadowData& _data = _store[_entity];
					if (!_data.isBuilt) BuildShadowModifiers(a_ctx, _entity, _animComp, *_pModel, _data);

					// 構えはガレージが毎フレーム書き直すので、設定を写し直す
					if (_data.hasStance)
					{
						if (const auto* _pStance = a_ctx.pWorld->RefData<Component::StancePoseComponent>(_entity))
						{
							for (auto& _modifier : _data.modifiers)
							{
								if (!std::holds_alternative<Anim::FixedPoseSettings>(_modifier.settings)) continue;
								_modifier.settings = MakeFixedPose(*_pStance, *_pModel);
								Anim::ResolvePoseModifierNodes(_modifier, *_pModel);
							}
						}
					}

					const auto _pose = _nodePosePool.GetRange(a_nodePoseArray[_i].nodePoseHandle);
					_data.pose.assign(_pose.begin(), _pose.end());
					_data.capturedPose.assign(_pose.begin(), _pose.end());
					_data.isCaptured = true;
				}
			}
		)
		.Reads<Component::AdditivePoseComponent, Component::LowerBodyTurnComponent, Component::StancePoseComponent>()
		.After("AnimatorSystem")
		.Before("AdditivePoseSystem");

		//--------------------------------------------------------------------------------------
		// 2. 写しに新しい計算を掛け、旧システムが掛け終わったポーズと比べる
		//--------------------------------------------------------------------------------------
		a_world.ActiveTask<const Component::ModelComponent, const Component::AnimatorComponent, const Component::AnimatorInputComponent, const Component::NodePoseComponent>(
			Engine::ECS::ESystemPhase::Animation,
			"AnimatorShadowCompare",
			[](
				Engine::ECS::Chunk* a_pChunk,
				uint32_t a_count,
				const Engine::ECS::SystemContext& a_ctx,
				const Component::ModelComponent* a_modelArray,
				const Component::AnimatorComponent* a_animatorArray,
				const Component::AnimatorInputComponent* a_inputArray,
				const Component::NodePoseComponent* a_nodePoseArray
			)
			{
				if (!IsShadowEnabled() || a_ctx.dt <= 0.0f) return;

				auto& _store = RefShadowStore()[a_ctx.pWorld];
				const auto& _nodePosePool = a_ctx.pWorld->GetResource<NodePosePool>();
				const auto& _instancePool = a_ctx.pWorld->GetResource<InstancePool>();

				for (uint32_t _i = 0; _i < a_count; ++_i)
				{
					const Component::AnimatorComponent& _animComp = a_animatorArray[_i];
					if (!_animComp.pAnimator) continue;

					const Engine::ECS::Entity _entity = a_pChunk->entityData[_i];
					auto _it = _store.find(_entity);
					if (_it == _store.end() || !_it->second.isCaptured) continue;
					ShadowData& _data = _it->second;
					_data.isCaptured = false;

					const auto* _pModel = a_ctx.pServices->pResourceManager->Get(a_modelArray[_i].handle);
					const auto* _pInstance = _instancePool.Get(_animComp.instanceHandle);
					if (!_pModel || !_pInstance) continue;

					Anim::PoseModifierContext _ctx;
					_ctx.pInput = &a_inputArray[_i].input;
					_ctx.pModel = _pModel;
					_ctx.pParams = &_animComp.pAnimator->GetParams();
					_ctx.pParamSet = &_pInstance->GetParam();
					_ctx.dt = a_ctx.dt;
					_ctx.stateAdditiveWeight = _pInstance->CalcAdditiveWeight(*_animComp.pAnimator, 0);
					Anim::ApplyPoseModifiers(_data.modifiers, _data.states, _ctx, _data.pose);

					int _worstNode = -1;
					const float _frameMax = ComparePose(_nodePosePool.GetRange(a_nodePoseArray[_i].nodePoseHandle), _data.pose, _worstNode);

					int _effectNode = -1;
					_data.maxEffect = (std::max)(_data.maxEffect, ComparePose(_data.capturedPose, _data.pose, _effectNode));

					++_data.comparedFrames;
					_data.maxDiff = (std::max)(_data.maxDiff, _frameMax);

					if (_frameMax > DIFF_EPSILON && _data.diffLogCount < DIFF_LOG_MAX)
					{
						++_data.diffLogCount;
						const auto& _nodes = _pModel->GetOriginalNodeVec();
						const char* _nodeName = (_worstNode >= 0 && static_cast<size_t>(_worstNode) < _nodes.size()) ? _nodes[_worstNode].name.c_str() : "?";
						ENGINE_WARNING("[AnimatorShadow] entity %llu : frame %u ノード %s が %.6f 違います",
							static_cast<unsigned long long>(_entity), _data.comparedFrames, _nodeName, _frameMax);
					}
					if (_data.comparedFrames % SUMMARY_INTERVAL == 0)
					{
						ENGINE_LOG("[AnimatorShadow] entity %llu : %u フレーム比べて、最大の差 %.6f(ポーズ処理 %zu 個、ポーズを動かした量の最大 %.4f)",
							static_cast<unsigned long long>(_entity), _data.comparedFrames, _data.maxDiff, _data.modifiers.size(), _data.maxEffect);
					}
				}
			}
		)
		.ReadsResource<InstancePool>()
		.After("StancePoseSystem")
		.Before("CalcNodeSystem");

		//--------------------------------------------------------------------------------------
		// 3. 消えたエンティティの影を捨てる
		//--------------------------------------------------------------------------------------
		a_world.ReleaseTask<const Component::AnimatorComponent>(
			"AnimatorShadowRelease",
			[](
				Engine::ECS::Chunk* a_pChunk,
				uint32_t a_count,
				const Engine::ECS::SystemContext& a_ctx,
				const Component::AnimatorComponent* /*a_animatorArray*/
			)
			{
				auto _storeIt = RefShadowStore().find(a_ctx.pWorld);
				if (_storeIt == RefShadowStore().end()) return;
				for (uint32_t _i = 0; _i < a_count; ++_i)
				{
					_storeIt->second.erase(a_pChunk->entityData[_i]);
				}
			}
		);
	}
}
