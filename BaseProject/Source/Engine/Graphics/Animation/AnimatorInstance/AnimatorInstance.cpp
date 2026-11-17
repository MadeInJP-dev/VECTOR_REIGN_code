#include "AnimatorInstance.h"

#include "../Animator/Animator.h"
#include "../Animator/AnimatorLayer/AnimatorGraph/AnimatorGraph.h"
#include "../AnimationEvaluator/AnimationEvaluator.h"
#include "../Animator/PoseModifier/PoseModifierApply.h"
#include "Engine/Resource/Data/Model/Model.h"
#include "Engine/Resource/Data/Animation/Animation.h"
#include "Engine/Resource/Manager/ResourceManager/ResourceManager.h"

namespace Engine::Graphics::Animation
{
	namespace
	{
		// ノードと、そこで再生するクリップ
		struct NodeClip
		{
			const AnimatorNode* pNode = nullptr;
			const Resource::AnimationData* pAni = nullptr;
		};

		/// <summary>
		/// グラフのノードと、そのクリップを引く
		/// </summary>
		/// <param name="a_ctx">更新に要るもの(クリップはリソースの持ち主から引く)</param>
		/// <param name="a_graph">レイヤーのグラフ</param>
		/// <param name="a_nodeIndex">ノードの番号</param>
		/// <param name="a_rOut">引いたノードとクリップ</param>
		/// <returns>両方引けたら true</returns>
		bool FindNodeClip(const AnimatorUpdateContext& a_ctx, const AnimatorGraph& a_graph, uint32_t a_nodeIndex, NodeClip& a_rOut)
		{
			a_rOut.pNode = a_graph.GetNode(a_nodeIndex);
			if (!a_rOut.pNode) return false;

			a_rOut.pAni = a_ctx.pModel ? a_ctx.pModel->GetAnimation(a_rOut.pNode->animIndex) : nullptr;
			return a_rOut.pAni != nullptr;
		}

		/// <summary>
		/// クリップの再生位置を進める(旧 AnimationSystem と同じ。ループは頭へ戻し、ループしなければ終わりで止める)
		/// </summary>
		/// <param name="a_dt">経過時間(秒)</param>
		/// <param name="a_clip">ノードとクリップ</param>
		/// <param name="a_rClipTime">進める再生位置</param>
		void AdvanceClipTime(float a_dt, const NodeClip& a_clip, float& a_rClipTime)
		{
			a_rClipTime += a_dt * a_clip.pNode->speed;
			if (a_rClipTime >= a_clip.pAni->maxLength)
			{
				a_rClipTime = a_clip.pNode->isLoop ? 0.0f : a_clip.pAni->maxLength;
			}
		}

		/// <summary>遷移の進み具合(0〜1)。遷移時間が 0 なら入りきっている</summary>
		/// <param name="a_transitionTime">入り始めてからの時間</param>
		/// <param name="a_maxTransitionTime">入りきるまでの時間</param>
		/// <returns>0〜1</returns>
		float CalcTransitionRate(float a_transitionTime, float a_maxTransitionTime)
		{
			if (a_maxTransitionTime <= 0.0f) return 1.0f;
			return std::clamp(a_transitionTime / a_maxTransitionTime, 0.0f, 1.0f);
		}

		/// <summary>
		/// 加算 : 基準のポーズからクリップまでの差を、下までの結果に重ねる
		/// </summary>
		/// <remarks>
		/// 行ベクトル規約(SimpleMath の q1 * q2 は「q1 の後に q2」)。
		/// クリップの回転 = 差 → 基準 の順に掛けたもの、として差を取り出し、下までの結果の前に掛ける
		/// </remarks>
		/// <param name="a_base">下までの結果(ローカル)</param>
		/// <param name="a_reference">基準のポーズ(クリップの最初のフレーム)</param>
		/// <param name="a_clip">クリップの今のポーズ</param>
		/// <param name="a_weight">効き(0〜1)</param>
		/// <returns>重ねた後のローカル行列</returns>
		Math::Matrix AddLocalMatrix(const Math::Matrix& a_base, const Math::Matrix& a_reference, const Math::Matrix& a_clip, float a_weight)
		{
			Math::Vector3 _baseScale, _baseTrans, _refScale, _refTrans, _clipScale, _clipTrans;
			Math::Quaternion _baseRot, _refRot, _clipRot;
			Math::Matrix(a_base).Decompose(_baseScale, _baseRot, _baseTrans);
			Math::Matrix(a_reference).Decompose(_refScale, _refRot, _refTrans);
			Math::Matrix(a_clip).Decompose(_clipScale, _clipRot, _clipTrans);

			// 回転の差
			const Math::Quaternion _deltaRot = Math::Quaternion::Slerp(Math::Quaternion::Identity(), _clipRot * _refRot.Inverse(), a_weight);
			Math::Quaternion _rot = _deltaRot * _baseRot;
			_rot.Normalize();

			// 位置の差
			const Math::Vector3 _trans = _baseTrans + (_clipTrans - _refTrans) * a_weight;

			// 拡縮の比(基準が 0 の軸は変えない)
			auto _ScaleRatio = [](float a_clipValue, float a_refValue) { return (std::abs(a_refValue) > 1.0e-6f) ? (a_clipValue / a_refValue) : 1.0f; };
			const Math::Vector3 _ratio(_ScaleRatio(_clipScale.x, _refScale.x), _ScaleRatio(_clipScale.y, _refScale.y), _ScaleRatio(_clipScale.z, _refScale.z));
			const Math::Vector3 _scale = _baseScale * Math::Vector3::Lerp(Math::Vector3::One(), _ratio, a_weight);

			return Math::Matrix::CreateScale(_scale) * Math::Matrix::CreateFromQuaternion(_rot) * Math::Matrix::CreateTranslation(_trans);
		}
	}

	//======================================================================================
	// 生成・破棄
	//======================================================================================
	void AnimatorInstance::Init(
		const Animator& a_animator,
		const Resource::Model& a_model,
		Pool::RangePool<Resource::NodePoseMatrix>& a_rNodePosePool,
		Pool::RangePool<Resource::BoneMatrix>& a_rBonePool)
	{
		// 作り直しのときは前の範囲を返してから取り直す(ノード数が変わっていることがある)
		Release(a_rNodePosePool, a_rBonePool);

		const auto& _nodes = a_model.GetOriginalNodeVec();
		const uint32_t _nodeCount = static_cast<uint32_t>(_nodes.size());
		const uint32_t _boneCount = static_cast<uint32_t>(a_model.GetBoneNodeVec().size());

		// ノードポーズ : local はバインドポーズで初期化する。
		// Identity にすると、アニメが触らないノードのバインド変換が消えて浮く原因になる
		if (_nodeCount > 0)
		{
			m_nodePoseHandle = a_rNodePosePool.AllocateRange(_nodeCount);
			auto _nodePose = a_rNodePosePool.RefRange(m_nodePoseHandle);
			for (size_t _n = 0; _n < _nodePose.size(); ++_n)
			{
				_nodePose[_n].local = (_n < _nodes.size()) ? Math::Matrix(_nodes[_n].localTransform) : Math::Matrix::Identity();
				_nodePose[_n].world = Math::Matrix::Identity();
			}
		}

		// ボーン行列
		if (_boneCount > 0)
		{
			m_skeletonPoseHandle = a_rBonePool.AllocateRange(_boneCount);
			for (auto& _bone : a_rBonePool.RefRange(m_skeletonPoseHandle))
			{
				_bone.mat = Math::Matrix::Identity();
			}
		}

		// パラメーターとレイヤーの状態
		a_animator.InitParamSet(m_param);

		m_layerStates.assign(a_animator.GetLayerCount(), LayerState{});
		for (size_t _i = 0; _i < m_layerStates.size(); ++_i)
		{
			const AnimatorLayer* _pLayer = a_animator.GetLayer(_i);
			if (!_pLayer || _pLayer->GetKind() != ELayerKind::StateGraph) continue;

			m_layerStates[_i].currentNodeIndex = _pLayer->GetGraph().GetStartNodeIndex();
			m_layerStates[_i].prevNodeIndex = m_layerStates[_i].currentNodeIndex;
		}

		// ポーズ処理の状態
		m_modifierStates.clear();
		for (const auto& _modifier : a_animator.GetPoseModifiers())
		{
			m_modifierStates.push_back(CreatePoseModifierState(_modifier));
		}

		// 作業用バッファはここで確保しておき、ワーカーの中では確保しない
		m_additiveReference.assign(_nodeCount, Math::Matrix::Identity());
		m_blendBuffer.Evaluate({}, std::span<const Resource::Node>(_nodes.data(), _nodes.size()), _nodeCount);

		m_structureVersion = a_animator.GetStructureVersion();
		m_isInitialized = true;
	}

	void AnimatorInstance::Release(
		Pool::RangePool<Resource::NodePoseMatrix>& a_rNodePosePool,
		Pool::RangePool<Resource::BoneMatrix>& a_rBonePool)
	{
		a_rNodePosePool.FreeRange(m_nodePoseHandle);
		a_rBonePool.FreeRange(m_skeletonPoseHandle);
		m_nodePoseHandle = {};
		m_skeletonPoseHandle = {};

		m_param = {};
		m_layerStates.clear();
		m_modifierStates.clear();
		m_additiveReference.clear();
		m_isInitialized = false;
	}

	bool AnimatorInstance::IsStale(const Animator& a_animator) const
	{
		return !m_isInitialized
			|| m_structureVersion != a_animator.GetStructureVersion()
			|| m_layerStates.size() != a_animator.GetLayerCount();
	}

	//======================================================================================
	// 更新
	//======================================================================================
	void AnimatorInstance::Update(const AnimatorUpdateContext& a_ctx, std::span<Resource::NodePoseMatrix> a_nodePose, std::span<Resource::BoneMatrix> a_bones)
	{
		if (!a_ctx.pAnimator || !a_ctx.pModel || !a_ctx.pResourceManager) return;
		if (IsStale(*a_ctx.pAnimator)) return;
		if (a_nodePose.empty()) return;

		// 状態を進めるのは時間が進んだときだけ(dt が 0 のフレームでもポーズは作る)
		const bool _isAdvance = (a_ctx.dt > 0.0f);

		if (_isAdvance) AdvanceStates(a_ctx);
		EvaluateLayers(a_ctx, a_nodePose);
		if (_isAdvance) AdvanceTimes(a_ctx);

		// ポーズ処理の列 : レイヤーの合成の後、world を組む前に掛ける
		if (a_ctx.isApplyPoseModifiers && a_ctx.pInput)
		{
			PoseModifierContext _modifierCtx;
			_modifierCtx.pInput = a_ctx.pInput;
			_modifierCtx.pModel = a_ctx.pModel;
			_modifierCtx.pParams = &a_ctx.pAnimator->GetParams();
			_modifierCtx.pParamSet = &m_param;
			_modifierCtx.dt = a_ctx.dt;
			_modifierCtx.stateAdditiveWeight = CalcAdditiveWeight(*a_ctx.pAnimator, 0);
			ApplyPoseModifiers(a_ctx.pAnimator->GetPoseModifiers(), m_modifierStates, _modifierCtx, a_nodePose);
		}

		if (!a_ctx.isBuildPose) return;
		BuildWorld(*a_ctx.pModel, a_nodePose);
		BuildBones(*a_ctx.pModel, a_nodePose, a_bones);
	}

	//======================================================================================
	// 更新の段
	//======================================================================================
	void AnimatorInstance::AdvanceStates(const AnimatorUpdateContext& a_ctx)
	{
		const Animator& _animator = *a_ctx.pAnimator;

		for (size_t _i = 0; _i < m_layerStates.size(); ++_i)
		{
			const AnimatorLayer* _pLayer = _animator.GetLayer(_i);
			if (!_pLayer) continue;

			LayerState& _state = m_layerStates[_i];

			//------------------------------------------------------------------------------
			// 単発 : トリガーが立っていたら頭から再生する(再生中でもやり直す)
			//------------------------------------------------------------------------------
			if (_pLayer->GetKind() == ELayerKind::OneShot)
			{
				const OneShotClip& _clip = _pLayer->GetOneShot();
				if (_clip.triggerParamHash == 0 || !m_param.GetBool(_clip.triggerParamHash, false)) continue;

				m_param.SetBool(_clip.triggerParamHash, false);

				OneShotState& _oneShot = _state.oneShot;
				if (!_oneShot.isPlaying)
				{
					// 入りの時間が無ければ最初のフレームから効かせる
					_oneShot.fadeInRate = (_clip.fadeInTime > 0.0f) ? 0.0f : 1.0f;
					_oneShot.weight = _oneShot.fadeInRate;
				}
				_oneShot.isPlaying = true;
				_oneShot.clipTime = 0.0f;
				continue;
			}

			//------------------------------------------------------------------------------
			// ステートグラフ
			//------------------------------------------------------------------------------
			const AnimatorGraph& _graph = _pLayer->GetGraph();

			// ノードが消えたなどで今の番号が使えなければ、開始ノードからやり直す
			if (_state.currentNodeIndex >= _graph.GetNodeCount())
			{
				_state = LayerState{};
				_state.currentNodeIndex = _graph.GetStartNodeIndex();
				_state.prevNodeIndex = _state.currentNodeIndex;
				if (_state.currentNodeIndex == ANIMATOR_INVALID_INDEX) continue;
			}

			_state.stateTime += a_ctx.dt;

			// 終了時間の判定に使う、入ってからの再生量(1 で1周)
			float _normalizedTime = 0.0f;
			NodeClip _clip = {};
			if (FindNodeClip(a_ctx, _graph, _state.currentNodeIndex, _clip) && _clip.pAni->maxLength > 0.0f)
			{
				_normalizedTime = _state.playedLength / _clip.pAni->maxLength;
			}

			float _blendDuration = 0.0f;
			const uint32_t _next = _animator.EvaluateTransition(_i, _state.currentNodeIndex, m_param, _normalizedTime, &_blendDuration);
			if (_next == _state.currentNodeIndex) continue;

			BeginTransition(_state, _blendDuration);
			_state.prevNodeIndex = _state.currentNodeIndex;
			_state.currentNodeIndex = _next;

			// 遷移したら時間を戻す(次のクリップは頭から)
			_state.stateTime = 0.0f;
			_state.clipTime = 0.0f;
			_state.playedLength = 0.0f;
		}
	}

	void AnimatorInstance::EvaluateLayers(const AnimatorUpdateContext& a_ctx, std::span<Resource::NodePoseMatrix> a_nodePose)
	{
		const Animator& _animator = *a_ctx.pAnimator;
		const Resource::Model& _model = *a_ctx.pModel;

		const auto& _nodes = _model.GetOriginalNodeVec();
		const size_t _nodeCount = (std::min)(a_nodePose.size(), _nodes.size());
		if (_nodeCount == 0) return;

		const std::span<const Resource::Node> _nodeSpan(_nodes.data(), _nodeCount);

		// 毎フレームバインドポーズから組み直す。
		// クリップが触らないノード(ルートの向きの補正など)がバインドのまま残るように
		for (size_t _n = 0; _n < _nodeCount; ++_n)
		{
			a_nodePose[_n].local = _nodes[_n].localTransform;
		}

		for (size_t _i = 0; _i < m_layerStates.size(); ++_i)
		{
			const AnimatorLayer* _pLayer = _animator.GetLayer(_i);
			if (!_pLayer) continue;

			const LayerState& _state = m_layerStates[_i];
			float _weight = CalcLayerWeight(_animator, _i);

			//------------------------------------------------------------------------------
			// このレイヤーだけのポーズを作る(バインドポーズから始めてクリップを書く)
			//------------------------------------------------------------------------------
			std::array<BlendBuffer::ClipSample, LayerState::FADE_MAX + 1> _samples = {};
			size_t _sampleCount = 0;
			const Resource::AnimationData* _pReferenceAni = nullptr;	// 加算の基準にするクリップ

			if (_pLayer->GetKind() == ELayerKind::OneShot)
			{
				if (!_state.oneShot.isPlaying) continue;
				_weight *= _state.oneShot.weight;

				const Resource::AnimationData* _pAni = a_ctx.pModel ? a_ctx.pModel->GetAnimation(_pLayer->GetOneShot().animIndex) : nullptr;
				if (!_pAni) continue;

				_samples[_sampleCount++] = { _pAni, _state.oneShot.clipTime, 1.0f };
				_pReferenceAni = _pAni;
			}
			else
			{
				const AnimatorGraph& _graph = _pLayer->GetGraph();

				NodeClip _current = {};
				if (!FindNodeClip(a_ctx, _graph, _state.currentNodeIndex, _current)) continue;

				// 消えていくノードを古い順に重ね、最後に今のノードを入り具合で混ぜる(クリップの無いノードは重ねない)
				for (uint32_t _f = 0; _f < _state.fadeCount; ++_f)
				{
					const AnimationFade& _fade = _state.fades[_f];
					NodeClip _fadeClip = {};
					if (!FindNodeClip(a_ctx, _graph, _fade.nodeIndex, _fadeClip)) continue;
					_samples[_sampleCount++] = { _fadeClip.pAni, _fade.clipTime, CalcTransitionRate(_fade.transitionTime, _fade.maxTransitionTime) };
				}
				_samples[_sampleCount++] = { _current.pAni, _state.clipTime, CalcTransitionRate(_state.transitionTime, _state.maxTransitionTime) };

				// 加算の基準は今のノードのクリップの最初のフレーム(消えていくノードの分も同じ基準で見る)
				_pReferenceAni = _current.pAni;
			}

			if (!(_weight > 0.0f)) continue;

			//------------------------------------------------------------------------------
			// 効く範囲 : 0 なら全身。選んでいるのにモデルに無いときは何もしない(旧 UpperAnimationSystem と同じ)
			//------------------------------------------------------------------------------
			const UINT _maskHash = _pLayer->GetBoneMaskHash();
			const Resource::BoneMask* _pMask = (_maskHash != 0) ? _model.FindBoneMask(_maskHash) : nullptr;
			if (_maskHash != 0 && !_pMask) continue;

			const auto _layerLocal = m_blendBuffer.Evaluate(std::span<const BlendBuffer::ClipSample>(_samples.data(), _sampleCount), _nodeSpan, _nodeCount);

			const bool _isAdditive = (_pLayer->GetBlend() == ELayerBlend::Additive);
			if (_isAdditive)
			{
				for (size_t _n = 0; _n < _nodeCount; ++_n)
				{
					m_additiveReference[_n] = _nodes[_n].localTransform;
				}
				ApplyClip(*_pReferenceAni, 0.0f, _nodeCount, [this](size_t a_idx) -> Math::Matrix& { return m_additiveReference[a_idx]; });
			}

			//------------------------------------------------------------------------------
			// 下までの結果へ重ねる
			//------------------------------------------------------------------------------
			auto _Composite = [&](size_t a_idx, float a_boneWeight)
				{
					const float _nodeWeight = a_boneWeight * _weight;
					if (_nodeWeight <= 0.0f) return;

					Math::Matrix& _rLocal = a_nodePose[a_idx].local;
					if (_isAdditive)
					{
						_rLocal = AddLocalMatrix(_rLocal, m_additiveReference[a_idx], _layerLocal[a_idx], (std::min)(_nodeWeight, 1.0f));
					}
					else if (_nodeWeight >= 1.0f)
					{
						// 重み 1 の上書きは補間せずにそのまま写す(基本レイヤーを旧版と同じ値にする)
						_rLocal = _layerLocal[a_idx];
					}
					else
					{
						_rLocal = BlendLocalMatrix(_rLocal, _layerLocal[a_idx], _nodeWeight);
					}
				};

			if (_pMask)
			{
				for (const auto& _bone : _pMask->bones)
				{
					if (_bone.nodeIndex >= _nodeCount) continue;
					_Composite(_bone.nodeIndex, _bone.weight);
				}
			}
			else
			{
				for (size_t _n = 0; _n < _nodeCount; ++_n)
				{
					_Composite(_n, 1.0f);
				}
			}
		}
	}

	void AnimatorInstance::AdvanceTimes(const AnimatorUpdateContext& a_ctx)
	{
		const Animator& _animator = *a_ctx.pAnimator;
		const float _dt = a_ctx.dt;

		for (size_t _i = 0; _i < m_layerStates.size(); ++_i)
		{
			const AnimatorLayer* _pLayer = _animator.GetLayer(_i);
			if (!_pLayer) continue;

			LayerState& _state = m_layerStates[_i];

			//------------------------------------------------------------------------------
			// 単発 : 再生位置を進め、入りと終わりのフェードで効きを決める。終わったら止める
			//------------------------------------------------------------------------------
			if (_pLayer->GetKind() == ELayerKind::OneShot)
			{
				OneShotState& _oneShot = _state.oneShot;
				if (!_oneShot.isPlaying) continue;

				const OneShotClip& _clip = _pLayer->GetOneShot();
				const Resource::AnimationData* _pAni = a_ctx.pModel ? a_ctx.pModel->GetAnimation(_clip.animIndex) : nullptr;
				if (!_pAni) { _oneShot = {}; continue; }

				_oneShot.clipTime += _dt * _clip.speed;
				if (_oneShot.clipTime >= _pAni->maxLength)
				{
					_oneShot = {};
					continue;
				}

				_oneShot.fadeInRate = (_clip.fadeInTime > 0.0f) ? (std::min)(_oneShot.fadeInRate + _dt / _clip.fadeInTime, 1.0f) : 1.0f;

				// 終わりまでの残り時間(秒)で抜いていく
				const float _remainSeconds = (_clip.speed > 0.0f) ? (_pAni->maxLength - _oneShot.clipTime) / _clip.speed : 0.0f;
				const float _fadeOutRate = (_clip.fadeOutTime > 0.0f) ? std::clamp(_remainSeconds / _clip.fadeOutTime, 0.0f, 1.0f) : 1.0f;

				_oneShot.weight = (std::min)(_oneShot.fadeInRate, _fadeOutRate);
				continue;
			}

			//------------------------------------------------------------------------------
			// ステートグラフ : 今のノードの再生位置と、遷移のブレンドを進める
			//------------------------------------------------------------------------------
			const AnimatorGraph& _graph = _pLayer->GetGraph();

			NodeClip _current = {};
			if (FindNodeClip(a_ctx, _graph, _state.currentNodeIndex, _current))
			{
				AdvanceClipTime(_dt, _current, _state.clipTime);

				// 入ってからの再生量。ループしないクリップは終わりで止まるので長さで頭打ち
				_state.playedLength += _dt * std::abs(_current.pNode->speed);
				if (!_current.pNode->isLoop)
				{
					_state.playedLength = (std::min)(_state.playedLength, _current.pAni->maxLength);
				}
			}

			if (_state.fadeCount == 0) continue;

			// 今のノードが入りきれば、消えていくものは全部見えない
			_state.transitionTime += _dt;
			if (_state.transitionTime >= _state.maxTransitionTime)
			{
				_state.fadeCount = 0;
				continue;
			}

			// 消えていくノードも再生を止めずに進める
			for (uint32_t _f = 0; _f < _state.fadeCount; ++_f)
			{
				AnimationFade& _fade = _state.fades[_f];
				_fade.transitionTime += _dt;

				NodeClip _fadeClip = {};
				if (FindNodeClip(a_ctx, _graph, _fade.nodeIndex, _fadeClip))
				{
					AdvanceClipTime(_dt, _fadeClip, _fade.clipTime);
				}
			}

			// 途中のものが入りきれば、それより古いものは見えないので捨てる
			for (uint32_t _f = _state.fadeCount - 1; _f > 0; --_f)
			{
				const AnimationFade& _fade = _state.fades[_f];
				if (CalcTransitionRate(_fade.transitionTime, _fade.maxTransitionTime) < 1.0f) continue;

				std::move(_state.fades.begin() + _f, _state.fades.begin() + _state.fadeCount, _state.fades.begin());
				_state.fadeCount -= _f;
				break;
			}
		}
	}

	void AnimatorInstance::BuildWorld(const Resource::Model& a_model, std::span<Resource::NodePoseMatrix> a_nodePose) const
	{
		for (int _rootIdx : a_model.GetRootNodeVec())
		{
			CalcNodeMatrix(_rootIdx, -1, &a_model, a_nodePose);
		}
	}

	void AnimatorInstance::BuildBones(const Resource::Model& a_model, std::span<const Resource::NodePoseMatrix> a_nodePose, std::span<Resource::BoneMatrix> a_bones) const
	{
		for (auto& _bone : a_bones)
		{
			_bone.mat = Math::Matrix::Identity();
		}

		const auto& _nodes = a_model.GetOriginalNodeVec();
		for (int _nodeIdx : a_model.GetBoneNodeVec())
		{
			// モデル差し替え直後などのサイズ不整合は落とさずに飛ばす
			if (_nodeIdx < 0 || static_cast<size_t>(_nodeIdx) >= a_nodePose.size() || static_cast<size_t>(_nodeIdx) >= _nodes.size()) continue;

			const auto& _node = _nodes[_nodeIdx];
			if (_node.boneIndex < 0 || static_cast<size_t>(_node.boneIndex) >= a_bones.size()) continue;

			a_bones[_node.boneIndex].mat = Math::Matrix(_node.boneInverseWorldMatrix) * a_nodePose[_nodeIdx].world;
		}
	}

	//======================================================================================
	// 補助
	//======================================================================================
	void AnimatorInstance::BeginTransition(LayerState& a_rState, float a_blendDuration)
	{
		if (a_blendDuration <= 0.0f)
		{
			a_rState.fadeCount = 0;
			a_rState.transitionTime = 0.0f;
			a_rState.maxTransitionTime = 0.0f;
			return;
		}

		// 積みきれないときは一番古いものを捨てる(一番下なので見た目への影響は小さい)
		if (a_rState.fadeCount >= LayerState::FADE_MAX)
		{
			std::move(a_rState.fades.begin() + 1, a_rState.fades.end(), a_rState.fades.begin());
			--a_rState.fadeCount;
		}

		AnimationFade& _fade = a_rState.fades[a_rState.fadeCount++];
		_fade.nodeIndex = a_rState.currentNodeIndex;
		_fade.clipTime = a_rState.clipTime;
		_fade.transitionTime = a_rState.transitionTime;
		_fade.maxTransitionTime = a_rState.maxTransitionTime;

		a_rState.transitionTime = 0.0f;
		a_rState.maxTransitionTime = a_blendDuration;
	}

	float AnimatorInstance::CalcLayerWeight(const Animator& a_animator, size_t a_layerIndex) const
	{
		const AnimatorLayer* _pLayer = a_animator.GetLayer(a_layerIndex);
		if (!_pLayer) return 0.0f;

		float _weight = _pLayer->GetWeight();

		const UINT _paramHash = _pLayer->GetWeightParamHash();
		if (_paramHash != 0)
		{
			const auto& _params = a_animator.GetParams();
			const uint32_t _paramIndex = FindParamIndex(_params, _paramHash);
			const float _default = (_paramIndex != ANIMATOR_INVALID_INDEX) ? _params[_paramIndex].defaultFloat : 1.0f;
			_weight *= m_param.GetFloat(_paramHash, _default);
		}

		return std::clamp(_weight, 0.0f, 1.0f);
	}

	//======================================================================================
	// 取得
	//======================================================================================
	const LayerState* AnimatorInstance::GetLayerState(size_t a_layerIndex) const
	{
		return (a_layerIndex < m_layerStates.size()) ? &m_layerStates[a_layerIndex] : nullptr;
	}

	uint32_t AnimatorInstance::GetCurrentNodeIndex(size_t a_layerIndex) const
	{
		return (a_layerIndex < m_layerStates.size()) ? m_layerStates[a_layerIndex].currentNodeIndex : ANIMATOR_INVALID_INDEX;
	}

	const AnimatorNode* AnimatorInstance::GetCurrentNode(const Animator& a_animator, size_t a_layerIndex) const
	{
		const AnimatorLayer* _pLayer = a_animator.GetLayer(a_layerIndex);
		if (!_pLayer || _pLayer->GetKind() != ELayerKind::StateGraph) return nullptr;

		return _pLayer->GetGraph().GetNode(GetCurrentNodeIndex(a_layerIndex));
	}

	bool AnimatorInstance::IsInState(const Animator& a_animator, size_t a_layerIndex, UINT a_nodeNameHash) const
	{
		const AnimatorNode* _pNode = GetCurrentNode(a_animator, a_layerIndex);
		return _pNode && _pNode->nameHash == a_nodeNameHash;
	}

	float AnimatorInstance::CalcAdditiveWeight(const Animator& a_animator, size_t a_layerIndex) const
	{
		const AnimatorLayer* _pLayer = a_animator.GetLayer(a_layerIndex);
		const LayerState* _pState = GetLayerState(a_layerIndex);
		if (!_pLayer || !_pState || _pLayer->GetKind() != ELayerKind::StateGraph) return 1.0f;

		const AnimatorGraph& _graph = _pLayer->GetGraph();
		float _weight = 1.0f;
		bool _hasWeight = false;

		// 旧 AdditivePoseSystem と同じ混ぜ方 : 古い順に重ね、後のものを入り具合で混ぜる
		auto _Mix = [&](uint32_t a_nodeIndex, float a_rate)
			{
				const AnimatorNode* _pNode = _graph.GetNode(a_nodeIndex);
				if (!_pNode) return;
				_weight = _hasWeight ? std::lerp(_weight, _pNode->additiveWeight, a_rate) : _pNode->additiveWeight;
				_hasWeight = true;
			};

		for (uint32_t _f = 0; _f < _pState->fadeCount; ++_f)
		{
			const AnimationFade& _fade = _pState->fades[_f];
			_Mix(_fade.nodeIndex, CalcTransitionRate(_fade.transitionTime, _fade.maxTransitionTime));
		}
		_Mix(_pState->currentNodeIndex, CalcTransitionRate(_pState->transitionTime, _pState->maxTransitionTime));

		return _weight;
	}
}
