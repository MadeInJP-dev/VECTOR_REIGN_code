#pragma once

//==========================================================================================
//
// モデルの中身(メッシュ・マテリアル・アニメーション)の指し方
//
// 中身はモデルが値で持つ(リソースマネージャーには預けない)。そのため Handle では指さない。
// Handle は「プールが発行する、世代つきの参照」で、独立した寿命を持つもの(モデル・テクスチャなど)に使う。
//
//   中の番号     : 持ち主の中の何番目か。種類ごとに別の型なので取り違えられない
//   中への参照   : 外から長く持つときの「持ち主のハンドル + 番号」。世代の確認は持ち主のハンドルが受け持つ
//
// 番号はモデルの中の並びの位置で、保存はしない。保存するときは名前から作った番号
// (Model::GetMaterialIDs / GetAnimationIDs)を使い、読み込んだときに中の番号へ引き当てる
//
//==========================================================================================

namespace Engine::Resource
{
	class Model;

	// 中の番号の印(型を分けるためだけのもの)
	struct MeshIndexTag {};
	struct MaterialIndexTag {};
	struct AnimationIndexTag {};

	using MeshIndex			= Engine::ID<MeshIndexTag, uint16_t>;		// モデルの中のメッシュの番号
	using MaterialIndex		= Engine::ID<MaterialIndexTag, uint16_t>;	// モデルの中のマテリアルの番号(描画コマンドの枠)
	using AnimationIndex	= Engine::ID<AnimationIndexTag, uint16_t>;	// モデルの中のアニメーションの番号

	/// <summary>
	/// 中への参照 : 持ち主のモデルと、その中の番号の組
	/// </summary>
	/// <remarks>
	/// モデルのハンドルが無効になれば、番号も一緒に無効と分かる。
	/// 中身を引くときは必ずモデルを引いてから、モデルの Get 系へ番号を渡す
	/// </remarks>
	/// <typeparam name="Index">中の番号の型</typeparam>
	template<typename Index>
	struct ModelPartRef
	{
		Handle<Model>	model = {};		// 持ち主
		Index			index = {};		// 持ち主の中の番号

		/// <summary>
		/// 両方そろっているか(指す先が今もあるかは、モデルを引いて確かめる)
		/// </summary>
		bool IsValid() const { return model.IsValid() && index.IsValid(); }

		bool operator==(const ModelPartRef&) const = default;
	};

	using MeshRef		= ModelPartRef<MeshIndex>;
	using AnimationRef	= ModelPartRef<AnimationIndex>;
}
