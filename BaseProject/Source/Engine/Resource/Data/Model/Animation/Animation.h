#pragma once

namespace Engine
{
	namespace Resource
	{
		/// <summary>アニメーションキー（クォータニオン : 回転など）</summary>
		struct AnimationKeyQuaternion
		{
			void Archive(Persistence::Archive& a_ar);

			float				time = 0;		// 時間
			Math::Quaternion	quat = {};			// クォータニオンデータ
		};

		/// <summary>アニメーションキー（ベクトル : 座標,拡縮など）</summary>
		struct AnimationKeyVector3
		{
			void Archive(Persistence::Archive& a_ar);

			float				time = 0;		// 時間
			Math::Vector3	vec = {};			// 3Dベクトルデータ
		};

		/// <summary>アニメーションノード</summary>
		struct AnimationNode
		{
			void Archive(Persistence::Archive& a_ar);

			int									nodeOffset = -1;	// 対象ノードのオフセット

			// 各チャンネル
			std::vector<AnimationKeyVector3>	translations = {};	// 座標キーリスト
			std::vector<AnimationKeyQuaternion> rotations = {};		// 回転キーリスト
			std::vector<AnimationKeyVector3>	scales = {};		// 拡縮キーリスト
		};

		/// <summary>アニメーションデータ</summary>
		struct AnimationData
		{

			AnimationData() = default;
			~AnimationData() = default;
			NON_COPYABLE_MOVABLE(AnimationData);

			/// <summary>解放</summary>
			void Release();

			/// <summary>読み書きはモデルの中として ModelIO</summary>
			void Archive(Persistence::Archive& a_ar);

			std::string						name = "none";			// アニメーション名
			float							maxLength = 0.0f;		// アニメーションの最大長さ(単位:フレーム)
			std::vector<AnimationNode>		nodes = {};				// アニメーションノードリスト
		};

	}
}