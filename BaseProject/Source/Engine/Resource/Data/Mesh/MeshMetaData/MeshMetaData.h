#pragma once
namespace Engine::Resource
{
	/// <summary>メッシュ用 面情報</summary>
	struct MeshFace
	{
		UINT idx[3];			// 三角形を構成する頂点のIndex
	};

	/// <summary>メッシュ用 サブセット情報</summary>
	struct MeshSubset
	{
		UINT materialNumber = 0;		// マテリアルナンバー
		UINT faceStart = 0;				// 面Index : このマテリアルで使用されている最初の面のIndex
		UINT faceCount = 0;				// 面数    : faceStartから、何枚の面が使用されているかの数
	};

	/// <summary>
	/// 共通メタデータ
	/// どのメッシュでも共通して使う軽いデータ
	/// </summary>
	struct MeshMetaData
	{
		/// <summary>作成</summary>
		void Create(
			const std::vector<MeshVertexFloat>& a_vertices, 
			const std::vector<MeshSubset>& a_subsets,
			bool a_isSkinMesh
		);

		/// <summary>解放</summary>
		void Release();

		std::vector<MeshSubset> subsets;
		DirectX::BoundingBox aabb;
		DirectX::BoundingSphere bSphere;
		bool isSkinMesh = false;
	};
}