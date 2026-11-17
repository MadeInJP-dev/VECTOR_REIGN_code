#pragma once

#include "../TransitionArrow/TransitionArrow.h"
#include "Engine/Resource/Data/Model/ModelPartIndex.h"

namespace Engine::Resource { struct AnimationData; }

namespace Engine::Graphics::Animation
{
	//===========================================
	// グラフの1ステート
	//
	// 再生するクリップと、そこから出ていく遷移矢印を持つ。
	// 外から指すときは GUID(名前を変えても切れない)。ゲーム側から「今このステートか」を
	// 引くときは名前のハッシュ。実行中は、読み込み時に作った番号で引く。
	// 設計図のデータだけなので struct にしている(処理はグラフ側)。
	//===========================================
	struct AnimatorNode
	{
		//-------------------------------------------
		// 識別
		//-------------------------------------------

		Core::GUID guid = {};		// 自身を指す唯一のID : ノード名が変わってもいいように
		std::string name = "";		// ノード名(グラフの中で重ならない)
		UINT nameHash = 0;			// ノード名のハッシュ(保存しない。読み込みで名前から作る)

		//-------------------------------------------
		// 再生
		//-------------------------------------------

		uint32_t animID = 0;							// モデルの中のアニメーションの番号(保存用。0 なら無し)
		Resource::AnimationIndex animIndex = {};		// 再生するアニメーション(モデルの中の番号。読み込み時に animID から引き当てる)
		float speed = 1.0f;								// 再生速度
		bool isLoop = false;							// ループ再生するかどうか

		// ポーズ処理の加算の効き。ステートごとに変えられる(例 : 速く動くステートは 0.6、狙わないステートは 0)
		float additiveWeight = 1.0f;

		//-------------------------------------------
		// 遷移
		//-------------------------------------------

		// 出ていく矢印。並び順が優先度
		std::vector<TransitionArrow> outArrows = {};

		//-------------------------------------------
		// エディター
		//-------------------------------------------

		Math::Vector2 editorPos = {};	// グラフ上の位置

		/// <summary>
		/// 保存・読み込み。読み込みでは名前からハッシュを作り直す
		/// </summary>
		/// <param name="a_ar">保存先・読み込み元</param>
		void Archive(Persistence::Archive& a_ar);
	};
}
