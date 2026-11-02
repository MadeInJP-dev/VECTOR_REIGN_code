#include "AnimationBlendBuffer.h"

namespace Engine::Graphics::Animation
{
	std::span<const Math::Matrix> BlendBuffer::Evaluate(
		std::span<const ClipSample> a_samples,
		std::span<const Engine::Resource::Node> a_nodes,
		size_t a_nodeCount
	)
	{
		const size_t _nodeCount = std::min(a_nodeCount, a_nodes.size());
		m_resultLocal.resize(_nodeCount);
		m_clipLocal.resize(_nodeCount);

		for (size_t _i = 0; _i < a_samples.size(); ++_i)
		{
			const ClipSample& _sample = a_samples[_i];

			// 先頭は結果へ直接書き、2つ目からは別に作って混ぜる
			std::vector<Math::Matrix>& _dst = (_i == 0) ? m_resultLocal : m_clipLocal;

			// クリップが触らないノードはバインドポーズのまま
			for (size_t _n = 0; _n < _nodeCount; ++_n)
			{
				_dst[_n] = a_nodes[_n].localTransform;
			}
			ApplyClip(*_sample.pAni, _sample.clipTime, _nodeCount,
				[&_dst](size_t a_idx) -> Math::Matrix& { return _dst[a_idx]; });

			if (_i == 0) continue;

			const float _rate = std::clamp(_sample.blendRate, 0.0f, 1.0f);
			for (size_t _n = 0; _n < _nodeCount; ++_n)
			{
				m_resultLocal[_n] = BlendLocalMatrix(m_resultLocal[_n], m_clipLocal[_n], _rate);
			}
		}

		return std::span<const Math::Matrix>(m_resultLocal.data(), _nodeCount);
	}
}
