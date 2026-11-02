#include "AnimationSystem.h"

#include "Application/ECS/World/APPWorld.h"

#include "Application/Components/Render/ModelComponent.h"
#include "Application/Components/Animation/AnimatorComponent.h"
#include "Application/Components/Animation/UpperAnimatorComponent.h"
#include "Application/Components/Animation/NodePoseComponent.h"

#include "Engine/Resource/Manager/ResourceManager/ResourceManager.h"
#include "Engine/Graphics/Animation/BlendBuffer/AnimationBlendBuffer.h"

namespace App::System
{
	namespace
	{
		using Engine::Graphics::Animation::ApplyClip;
		using Engine::Graphics::Animation::BlendBuffer;

		// ワーカーで回るので、作業用のバッファはスレッドごとに持って使い回す
		BlendBuffer& RefThreadBlendBuffer()
		{
			thread_local BlendBuffer t_blendBuffer;
			return t_blendBuffer;
		}

		// レイヤーのステートで再生するもの
		struct LayerClip
		{
			const Engine::Resource::AnimatorNode* pNode = nullptr;		// 速さ・ループ
			const Engine::Resource::AnimationData* pAni = nullptr;		// クリップ
		};

		//----------------------------------------------------------------------------------
		// レイヤーのステートのノードとクリップを引く。どちらかが引けなければ false
		//----------------------------------------------------------------------------------
		bool FindStateClip(const Engine::ECS::SystemContext& a_ctx, const Component::AnimatorLayer& a_layer, UINT a_stateHash, LayerClip& a_rOut)
		{
			const auto* _pAnimator = a_ctx.pServices->pResourceManager->Get(a_layer.animatorHandle);
			if (!_pAnimator) return false;

			a_rOut.pNode = _pAnimator->GetStateNode(a_stateHash);
			if (!a_rOut.pNode) return false;

			a_rOut.pAni = a_ctx.pServices->pResourceManager->Get(a_rOut.pNode->playAnimData);
			return a_rOut.pAni != nullptr;
		}

		//----------------------------------------------------------------------------------
		// クリップの再生位置を進める
		//----------------------------------------------------------------------------------
		void AdvanceClipTime(const Engine::ECS::SystemContext& a_ctx, const LayerClip& a_clip, float& a_rClipTime)
		{
			a_rClipTime += a_ctx.dt * a_clip.pNode->speed;

			if (a_rClipTime >= a_clip.pAni->maxLength)
			{
				if (a_clip.pNode->isLoop)
				{
					a_rClipTime = 0.0f;
				}
				else
				{
					a_rClipTime = a_clip.pAni->maxLength;
				}
			}
		}

		//----------------------------------------------------------------------------------
		// 遷移のブレンドを進める : 消えていくステートも再生を止めずに進め、入りきったら捨てる
		//----------------------------------------------------------------------------------
		void AdvanceTransition(const Engine::ECS::SystemContext& a_ctx, Component::AnimatorLayer& a_layer)
		{
			if (a_layer.fadeCount == 0) return;

			// 今のステートが入りきれば、消えていくものは全部見えない
			a_layer.transitionTime += a_ctx.dt;
			if (a_layer.transitionTime >= a_layer.maxTransitionTime)
			{
				a_layer.fadeCount = 0;
				return;
			}

			for (uint32_t _i = 0; _i < a_layer.fadeCount; ++_i)
			{
				Component::AnimatorFade& _fade = a_layer.fades[_i];
				_fade.transitionTime += a_ctx.dt;

				LayerClip _clip = {};
				if (FindStateClip(a_ctx, a_layer, _fade.stateHash, _clip))
				{
					AdvanceClipTime(a_ctx, _clip, _fade.clipTime);
				}
			}

			// 途中のものが入りきれば、それより古いものは見えないので捨てる
			for (uint32_t _i = a_layer.fadeCount - 1; _i > 0; --_i)
			{
				const Component::AnimatorFade& _fade = a_layer.fades[_i];
				if (Component::CalcTransitionRate(_fade.transitionTime, _fade.maxTransitionTime) < 1.0f) continue;

				std::move(a_layer.fades.begin() + _i, a_layer.fades.begin() + a_layer.fadeCount, a_layer.fades.begin());
				a_layer.fadeCount -= _i;
				break;
			}
		}

		//----------------------------------------------------------------------------------
		// 消えていくステートと今のステートを重ねて、ブレンドしたポーズを作る
		//----------------------------------------------------------------------------------
		std::span<const Math::Matrix> EvaluateLayerPose(
			const Engine::ECS::SystemContext& a_ctx,
			const Component::AnimatorLayer& a_layer,
			const LayerClip& a_clip,
			std::span<const Engine::Resource::Node> a_nodes,
			size_t a_nodeCount
		)
		{
			std::array<BlendBuffer::ClipSample, Component::AnimatorLayer::FADE_MAX + 1> _samples = {};
			size_t _sampleCount = 0;

			for (uint32_t _i = 0; _i < a_layer.fadeCount; ++_i)
			{
				const Component::AnimatorFade& _fade = a_layer.fades[_i];

				// クリップの無いステートは重ねない
				LayerClip _fadeClip = {};
				if (!FindStateClip(a_ctx, a_layer, _fade.stateHash, _fadeClip)) continue;

				_samples[_sampleCount++] = { _fadeClip.pAni, _fade.clipTime, Component::CalcTransitionRate(_fade.transitionTime, _fade.maxTransitionTime) };
			}
			_samples[_sampleCount++] = { a_clip.pAni, a_layer.clipTime, Component::CalcTransitionRate(a_layer.transitionTime, a_layer.maxTransitionTime) };

			return RefThreadBlendBuffer().Evaluate(std::span<const BlendBuffer::ClipSample>(_samples.data(), _sampleCount), a_nodes, a_nodeCount);
		}

		//----------------------------------------------------------------------------------
		// 基本レイヤー : バインドポーズへ戻してから、クリップで全身を書く
		//----------------------------------------------------------------------------------
		void UpdateBaseLayer(
			const Engine::ECS::SystemContext& a_ctx,
			const Component::ModelComponent& a_modelComp,
			Component::AnimatorLayer& a_layer,
			Component::NodePoseComponent& a_nodeposeComp
		)
		{
			// モデル取得
			const auto* _pModel = a_ctx.pServices->pResourceManager->Get(a_modelComp.handle);
			if (!_pModel) return;

			// 今のステートのクリップ(速さ・ループはノードから)
			LayerClip _clip = {};
			if (!FindStateClip(a_ctx, a_layer, a_layer.currentStateHash, _clip)) return;

			// ノードポーズ行列配列取得
			auto& _nodePosePool = a_ctx.pWorld->RefResource<Engine::Pool::RangePool<Engine::Resource::NodePoseMatrix>>();
			auto _nodePoseVec = _nodePosePool.RefRange(a_nodeposeComp.nodePoseHandle);
			if (_nodePoseVec.empty()) return;

			// チャンネル適用前に、全ノードのlocalをモデルのバインドポーズで毎フレームリセットする。
			// これをしないと、クリップが触らないノード(ルート/アーマチュアの向き補正や
			// 腰オフセット等)がIdentityのまま残り、斜め上を向いて浮く原因になる。
			const auto& _nodes = _pModel->GetOriginalNodeVec();
			for (size_t _n = 0; _n < _nodePoseVec.size() && _n < _nodes.size(); ++_n)
			{
				_nodePoseVec[_n].local = _nodes[_n].localTransform;
			}

			// アニメーション評価
			if (a_layer.fadeCount > 0)
			{
				// 遷移時 : クロスフェード
				const auto _blendedLocal = EvaluateLayerPose(a_ctx, a_layer, _clip, _nodes, _nodePoseVec.size());
				for (size_t _n = 0; _n < _blendedLocal.size(); ++_n)
				{
					_nodePoseVec[_n].local = _blendedLocal[_n];
				}
			}
			else
			{
				// 通常時

				// すべてのアニメーションノードの行列保管を実行する
				ApplyClip(
					*_clip.pAni,
					a_layer.clipTime,
					_nodePoseVec.size(),
					[&_nodePoseVec](size_t a_idx) -> Math::Matrix&
					{
						return _nodePoseVec[a_idx].local;
					}
				);
			}

			// アニメーションタイム進行
			AdvanceClipTime(a_ctx, _clip, a_layer.clipTime);

			// 遷移状態進行
			AdvanceTransition(a_ctx, a_layer);
		}

		//----------------------------------------------------------------------------------
		// 上に重ねるレイヤー : 基本レイヤーが書いた配列を、ボーンレイヤーに載っているノードだけ上書きする
		//----------------------------------------------------------------------------------
		void UpdateUpperLayer(const Engine::ECS::SystemContext& a_ctx, const Component::ModelComponent& a_modelComp, Component::UpperAnimatorComponent& a_upperComp, Component::NodePoseComponent& a_nodeposeComp)
		{
			Component::AnimatorLayer& _layer = a_upperComp.layer;

			// モデル取得
			const auto* _pModel = a_ctx.pServices->pResourceManager->Get(a_modelComp.handle);
			if (!_pModel) return;

			// 今のステートのクリップ
			LayerClip _clip = {};
			if (!FindStateClip(a_ctx, _layer, _layer.currentStateHash, _clip)) return;

			// ノードポーズ行列配列取得
			auto& _nodePosePool = a_ctx.pWorld->RefResource<Engine::Pool::RangePool<Engine::Resource::NodePoseMatrix>>();
			auto _nodePoseVec = _nodePosePool.RefRange(a_nodeposeComp.nodePoseHandle);
			if (_nodePoseVec.empty()) return;

			// ボーンレイヤー : 0 なら全身。
			// 選んでいるのにモデルに無い(モデル差し替え直後など)ときは、全身にかけずに何もしない
			const Engine::Resource::BoneMask* _pMask = nullptr;
			if (_layer.boneMaskHash != 0)
			{
				_pMask = _pModel->FindBoneMask(_layer.boneMaskHash);
			}
			const bool _hasTarget = (_layer.boneMaskHash == 0) || (_pMask != nullptr);

			// 効きが0でも再生位置は進める(効きを戻したときに止まっていた所から始まらないように)
			const float _layerWeight = std::clamp(a_upperComp.weight, 0.0f, 1.0f);
			if (_hasTarget && _layerWeight > 0.0f)
			{
				const auto& _nodes = _pModel->GetOriginalNodeVec();
				const size_t _nodeCount = std::min(_nodePoseVec.size(), _nodes.size());

				// このレイヤーだけのポーズを作る。
				// 基本レイヤーと同じく、バインドポーズから始めてクリップのチャンネルを書く
				// (重み1なら、このクリップを基本レイヤーで再生したのと同じ見た目になる)。
				const auto _layerLocal = EvaluateLayerPose(a_ctx, _layer, _clip, _nodes, _nodeCount);

				// 基本レイヤーの結果へ重ねる(重み1なら上書き、途中なら TRS で補間)
				auto _Overwrite = [&](size_t a_idx, float a_boneWeight)
					{
						const float _weight = a_boneWeight * _layerWeight;
						if (_weight <= 0.0f) return;
						_nodePoseVec[a_idx].local = Engine::Graphics::Animation::BlendLocalMatrix(_nodePoseVec[a_idx].local, _layerLocal[a_idx], _weight);
					};

				if (_pMask)
				{
					for (const auto& _bone : _pMask->bones)
					{
						if (_bone.nodeIndex >= _nodeCount) continue;
						_Overwrite(_bone.nodeIndex, _bone.weight);
					}
				}
				else
				{
					for (size_t _n = 0; _n < _nodeCount; ++_n)
					{
						_Overwrite(_n, 1.0f);
					}
				}
			}

			// アニメーションタイム進行
			AdvanceClipTime(a_ctx, _clip, _layer.clipTime);

			// 遷移状態進行
			AdvanceTransition(a_ctx, _layer);
		}
	}

	void AnimationSystem::Init(App::ECS::APPWorld& a_world)
	{
		// 自分のチャンクとプールの自分の範囲だけを書くので、チャンクを分けてワーカーで回す
		a_world.ActiveJobTask<const Component::ModelComponent, Component::AnimatorComponent, Component::NodePoseComponent>(
			Engine::ECS::ESystemType::Animation,
			"AnimationSystem",
			[](
				Engine::ECS::Chunk* /*a_pChunk*/,
				uint32_t a_count,
				const Engine::ECS::SystemContext& a_ctx,
				Component::ActiveTag* /*a_tags*/,
				const Component::ModelComponent* a_modelArray,
				Component::AnimatorComponent* a_animatorArray,
				Component::NodePoseComponent* a_NodePoseArray
			)
			{
				for (size_t _i = 0; _i < a_count; ++_i)
				{
					// 基本レイヤー : 全身
					UpdateBaseLayer(a_ctx, a_modelArray[_i], a_animatorArray[_i].baseLayer, a_NodePoseArray[_i]);
				}
			}
		);

		//--------------------------------------------------------------------------------------
		// アニメーションレイヤリング : 基本レイヤーが書いた配列へ、上に重ねるレイヤーを書く
		//--------------------------------------------------------------------------------------
		a_world.ActiveJobTask<const Component::ModelComponent, Component::UpperAnimatorComponent, Component::NodePoseComponent>(
			Engine::ECS::ESystemType::Animation,
			"UpperAnimationSystem",
			[](
				Engine::ECS::Chunk* /*a_pChunk*/,
				uint32_t a_count,
				const Engine::ECS::SystemContext& a_ctx,
				Component::ActiveTag* /*a_tags*/,
				const Component::ModelComponent* a_modelArray,
				Component::UpperAnimatorComponent* a_upperArray,
				Component::NodePoseComponent* a_NodePoseArray
			)
			{
				for (size_t _i = 0; _i < a_count; ++_i)
				{
					UpdateUpperLayer(a_ctx, a_modelArray[_i], a_upperArray[_i], a_NodePoseArray[_i]);
				}
			}
		)
		// 順序 : 基本レイヤーを書いた後に上書きする(書き手同士なので向きを決めておく)
		.After("AnimationSystem");
	}
}
