#pragma once
namespace Engine::Graphics::Animation
{
	struct SkinningMeshData
	{
		// コンピュートシェーダーで書き込む変形後のバッファ
		RangeHandle<Resource::AnimatedVertex> animatedVertexHandle = {};

		// どのメッシュの参照先か(モデルの中の番号)
		Resource::MeshIndex meshIndex = {};
	};

	struct AnimatedMeshVertex
	{
		std::vector<Graphics::Animation::SkinningMeshData> meshDataVec = {};
	};
}