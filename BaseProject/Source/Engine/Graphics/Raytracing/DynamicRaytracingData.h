#pragma once
#include "Engine/Graphics/Raytracing/BLAS/BLAS.h"
#include "Engine/Resource/Data/Model/ModelPartIndex.h"

namespace Engine::Graphics::Raytracing
{
	// ===================================================================================
	// アニメーションするモデルのレイトレ用データ
	//
	// スキニング後の頂点でメッシュごとに BLAS を作り直すので、
	// 静的なモデルと違ってインスタンスごとに BLAS と変形後のバッファを持つ。
	// ===================================================================================

	/// <summary>1メッシュにつき一つ</summary>
	struct SkinningMeshData
	{
		// コンピュートシェーダーで書き込む変形後のバッファ
		RangeHandle<Resource::AnimatedVertex> animatedVertexHandle = {};

		// インスタンス専用のBLAS
		Graphics::Raytracing::BLAS instanceBLAS;

		// どのメッシュの参照先か(モデルの中の番号。モデルは初期化の要求が持っている)
		Resource::MeshIndex meshIndex = {};
	};

	/// <summary>
	/// レイアニメーション用構造体
	/// </summary>
	struct DynamicRaytracingData
	{
		// モデルのスキニングするメッシュすべて
		std::vector<SkinningMeshData> meshDataVec;
	};

	struct DynamicRaytracingInitRequest
	{
		Handle<Graphics::Animation::SkinningMeshData> skinningInstanceHandle = {};

		// 初期化先のハンドル
		Handle<DynamicRaytracingData> dynamicInstanceHandle;
		// 初期化に必要な元モデルのハンドル
		Engine::Handle<Engine::Resource::Model> modelHandle;
	};

	struct DynamicRaytracingRequest
	{
		Math::Matrix worldMat;				// ワールド行列
		Math::Color colorScale;			// 色スケール
		Math::Vector3 emissiveScale;		// エミッシブスケール
		Math::Vector3 emissiveAdd;			// 自己発光(加算・1.0超え可)

		Engine::Handle<DynamicRaytracingData> dynamicHandle = {};
		Engine::Handle<Resource::NodePoseMatrix> nodePoseHandle = {};
	};
}
