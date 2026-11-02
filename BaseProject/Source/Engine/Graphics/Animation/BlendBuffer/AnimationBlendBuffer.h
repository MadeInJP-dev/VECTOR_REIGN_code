#pragma once
namespace Engine::Graphics::Animation
{
	//----------------------------------------------------------------------------------
	// クリップのチャンネルをローカル行列の配列へ書く
	//----------------------------------------------------------------------------------
	template<class LocalFunc>
	void ApplyClip(const Engine::Resource::AnimationData& a_ani, float a_clipTime, size_t a_nodeCount, LocalFunc a_refLocal)
	{
		for (size_t _j = 0; _j < a_ani.nodes.size(); ++_j)
		{
			UINT _idx = a_ani.nodes[_j].nodeOffset;

			// モデル差し替え直後などは、ステートマシンが旧モデル用の
			// アニメーションを指したままのことがある。範囲外のチャンネルは適用せずスキップする
			if (_idx >= a_nodeCount) continue;

			Engine::Graphics::Animation::Interpolate(a_ani.nodes[_j], a_clipTime, a_refLocal(_idx));
		}
	}

	//================================================================================
	// ブレンド用一時バッファクラス
	//
	// 複数のクリップを評価して重ねるときの作業場所。
	// ワーカーごとに thread_local で1つ持って使い回す(ロックも毎回の確保もいらない)
	//================================================================================
	class BlendBuffer
	{
	public:
		// 重ねるクリップ1つぶん
		struct ClipSample
		{
			const Engine::Resource::AnimationData* pAni = nullptr;
			float clipTime = 0.0f;
			float blendRate = 1.0f;		// 下に重なった結果へ混ぜる割合(先頭のクリップでは使わない)
		};

		// クリップを先頭から順に評価して重ねる。どのクリップもバインドポーズから始める。
		// 戻り値は a_nodeCount 個のローカル行列で、次に Evaluate を呼ぶまで有効
		std::span<const Math::Matrix> Evaluate(
			std::span<const ClipSample> a_samples,
			std::span<const Engine::Resource::Node> a_nodes,
			size_t a_nodeCount
		);

	private:
		std::vector<Math::Matrix> m_resultLocal;	// 重ねた結果
		std::vector<Math::Matrix> m_clipLocal;		// いま評価しているクリップ
	};
}
