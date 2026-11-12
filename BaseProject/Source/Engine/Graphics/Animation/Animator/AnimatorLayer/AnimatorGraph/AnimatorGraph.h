#pragma once

#include "AnimatorNode/AnimatorNode.h"

namespace Engine::Resource { class Model; }

namespace Engine::Graphics::Animation
{
	//===========================================
	// レイヤー1つぶんのステートグラフ(設計図)
	//
	// ノードの並びと、ノード同士のつながり(矢印はノードが持つ)を持ち、
	// 渡されたパラメーターで次のステートを決める。
	//
	// ・保存するのは GUID だけ。番号(GUID → 番号、名前 → 番号、矢印の遷移先)は
	//   ノードの追加・削除のたびにこのクラスが作り直す
	// ・実行中は読み取り専用。ステートの番号・再生位置などはインスタンス側が持つ
	// ・ノードの番号は追加・削除で変わる。エディターが選択を持つときは GUID で持つ
	//===========================================
	class AnimatorGraph
	{
	public:

		AnimatorGraph() = default;
		~AnimatorGraph() = default;
		NON_COPYABLE_MOVABLE(AnimatorGraph);

		//--------------------------------------------------------------------------------------------
		// 遷移評価
		//--------------------------------------------------------------------------------------------

		/// <summary>
		/// 今のステートから出ている矢印を並び順に見て、次のステートを決める
		/// </summary>
		/// <remarks>
		/// 最初に条件をすべて満たした矢印の遷移先を返し、その矢印が使った Trigger を false に戻す。
		/// どれも満たさなければ今のステートのまま。
		/// 書き換えるのは a_rParamSet だけなので、1体ぶんの値を1つのワーカーが持つ限りスレッドをまたいで呼べる
		/// </remarks>
		/// <param name="a_currentIndex">今のステートの番号</param>
		/// <param name="a_params">パラメーターの定義(アニメーター全体で共通)</param>
		/// <param name="a_rParamSet">パラメーターの値</param>
		/// <param name="a_normalizedTime">今のステートに入ってからの再生量をクリップの長さで割った値(終了時間の判定に使う)</param>
		/// <param name="a_pOutBlendDuration">渡すと、遷移したときに矢印のブレンド時間(秒)を書く</param>
		/// <returns>次のステートの番号。遷移しなければ a_currentIndex</returns>
		uint32_t EvaluateTransition(uint32_t a_currentIndex, const std::vector<AnimatorParam>& a_params, ParamSet& a_rParamSet, float a_normalizedTime, float* a_pOutBlendDuration = nullptr) const;

		/// <summary>開始ステートの番号を返す</summary>
		/// <returns>番号。ノードが無ければ ANIMATOR_INVALID_INDEX</returns>
		uint32_t GetStartNodeIndex() const { return m_startNodeIndex; }

		//--------------------------------------------------------------------------------------------
		// ノード操作(エディター)
		//--------------------------------------------------------------------------------------------

		/// <summary>
		/// ノードを新しく作る。GUID はここで振る
		/// </summary>
		/// <remarks>
		/// 名前が重なるときは後ろに番号を付ける。最初のノードは開始ステートになる。
		/// 返す参照は、次にノードを足すか消すまでしか持たない(並びの vector が伸びるため)
		/// </remarks>
		/// <param name="a_name">ノード名</param>
		/// <returns>作ったノード</returns>
		AnimatorNode& AddNode(const std::string& a_name);

		/// <summary>
		/// ノードを消す。このノードへ入る矢印も消し、開始ステートだったら先頭のノードへ付け替える
		/// </summary>
		/// <param name="a_guid">消すノード</param>
		void RemoveNode(const Core::GUID& a_guid);

		/// <summary>
		/// ノードの名前を変える
		/// </summary>
		/// <param name="a_guid">変えるノード</param>
		/// <param name="a_name">新しい名前</param>
		/// <returns>変えられたら true。ノードが無いか、ほかのノードと名前が重なるときは false</returns>
		bool RenameNode(const Core::GUID& a_guid, const std::string& a_name);

		/// <summary>開始ステートを変える</summary>
		/// <param name="a_guid">開始にするノード。グラフに無ければ何もしない</param>
		void SetStartNode(const Core::GUID& a_guid);

		//--------------------------------------------------------------------------------------------
		// 矢印操作(エディター)
		//--------------------------------------------------------------------------------------------

		/// <summary>
		/// 矢印を足す。遷移元の矢印の末尾(いちばん優先度が低い)に入る
		/// </summary>
		/// <remarks>同じノードの組に何本でも引ける(条件の違う矢印を並べるため)</remarks>
		/// <param name="a_srcGUID">遷移元</param>
		/// <param name="a_dstGUID">遷移先</param>
		/// <returns>足した矢印。どちらかのノードが無いときは nullptr。次にノードや矢印を足すか消すまで有効</returns>
		TransitionArrow* AddArrow(const Core::GUID& a_srcGUID, const Core::GUID& a_dstGUID);

		/// <summary>矢印を消す</summary>
		/// <param name="a_srcGUID">遷移元</param>
		/// <param name="a_arrowIndex">遷移元の矢印の中の番号</param>
		void RemoveArrow(const Core::GUID& a_srcGUID, size_t a_arrowIndex);

		/// <summary>矢印の優先度(並び順)を変える</summary>
		/// <param name="a_srcGUID">遷移元</param>
		/// <param name="a_fromIndex">動かす矢印の番号</param>
		/// <param name="a_toIndex">動かした後の番号</param>
		void MoveArrow(const Core::GUID& a_srcGUID, size_t a_fromIndex, size_t a_toIndex);

		//--------------------------------------------------------------------------------------------
		// パラメーターの参照(アニメーターから呼ぶ)
		//--------------------------------------------------------------------------------------------

		/// <summary>このパラメーターを使っている条件を消す</summary>
		/// <param name="a_paramHash">消したパラメーターのハッシュ</param>
		void RemoveParamReferences(UINT a_paramHash);

		/// <summary>条件が指すパラメーターを付け替える(パラメーターの名前を変えたとき)</summary>
		/// <param name="a_oldHash">前のハッシュ</param>
		/// <param name="a_newHash">新しいハッシュ</param>
		void ReplaceParamReferences(UINT a_oldHash, UINT a_newHash);

		/// <summary>
		/// 条件が指すパラメーターの番号を作り直す
		/// </summary>
		/// <remarks>読み込み後と、パラメーターの一覧や条件を変えた後に呼ぶ</remarks>
		/// <param name="a_params">パラメーターの定義</param>
		void ResolveParamIndices(const std::vector<AnimatorParam>& a_params);

		//--------------------------------------------------------------------------------------------
		// アニメーションの参照
		//--------------------------------------------------------------------------------------------

		/// <summary>各ノードの animID から再生するアニメーションのハンドルを引く</summary>
		/// <param name="a_model">アニメーターが参照するモデル</param>
		void ResolveAnimations(const Resource::Model& a_model);

		/// <summary>各ノードのハンドルから animID を書き戻す(保存の前に呼ぶ)</summary>
		/// <param name="a_model">アニメーターが参照するモデル</param>
		void SyncAnimationIDs(const Resource::Model& a_model);

		//--------------------------------------------------------------------------------------------
		// 取得
		//--------------------------------------------------------------------------------------------

		/// <summary>GUID からノードの番号を引く</summary>
		/// <param name="a_guid">ノードの GUID</param>
		/// <returns>番号。無ければ ANIMATOR_INVALID_INDEX</returns>
		uint32_t FindNodeIndex(const Core::GUID& a_guid) const;

		/// <summary>名前のハッシュからノードの番号を引く(ゲーム側から「今このステートか」を見るとき)</summary>
		/// <param name="a_nameHash">ノード名のハッシュ</param>
		/// <returns>番号。無ければ ANIMATOR_INVALID_INDEX</returns>
		uint32_t FindNodeIndexByName(UINT a_nameHash) const;

		/// <summary>番号からノードを引く</summary>
		/// <param name="a_index">ノードの番号</param>
		/// <returns>ノード。範囲外なら nullptr</returns>
		const AnimatorNode* GetNode(uint32_t a_index) const;

		/// <summary>
		/// 番号からノードを引く(エディターで中身を書き換える)
		/// </summary>
		/// <remarks>
		/// 名前は RenameNode、矢印の追加・削除は AddArrow / RemoveArrow で変える。
		/// 条件を書き換えたら、アニメーターの RebuildReferences を呼ぶ
		/// </remarks>
		/// <param name="a_index">ノードの番号</param>
		/// <returns>ノード。範囲外なら nullptr</returns>
		AnimatorNode* RefNode(uint32_t a_index);

		/// <summary>ノードの数を返す</summary>
		uint32_t GetNodeCount() const { return static_cast<uint32_t>(m_nodes.size()); }

		/// <summary>ノードの並びを返す</summary>
		const std::vector<AnimatorNode>& GetNodes() const { return m_nodes; }

		/// <summary>開始ステートの GUID を返す</summary>
		const Core::GUID& GetStartNodeGUID() const { return m_startNodeGUID; }

		//--------------------------------------------------------------------------------------------
		// 保存
		//--------------------------------------------------------------------------------------------

		/// <summary>
		/// 保存・読み込み。読み込みではノードの番号まで作り直す(パラメーターの番号は ResolveParamIndices)
		/// </summary>
		/// <param name="a_ar">保存先・読み込み元</param>
		void Archive(Persistence::Archive& a_ar);

		/// <summary>すべてのノードを消す</summary>
		void Clear();

	private:

		/// <summary>
		/// GUID → 番号・名前 → 番号の表と、矢印の遷移先の番号・開始ステートの番号を作り直す
		/// </summary>
		/// <remarks>遷移先が無い矢印はここで消す(消したノードを指したまま残さない)</remarks>
		void RebuildNodeIndices();

		/// <summary>
		/// グラフの中で重ならない名前を作る
		/// </summary>
		/// <param name="a_name">付けたい名前</param>
		/// <returns>重ならなければ a_name、重なれば後ろに番号を付けた名前</returns>
		std::string MakeUniqueNodeName(const std::string& a_name) const;

	private:

		// 開始ステート
		Core::GUID m_startNodeGUID = {};
		uint32_t m_startNodeIndex = ANIMATOR_INVALID_INDEX;	// 保存しない

		// ノードの並び
		std::vector<AnimatorNode> m_nodes = {};

		// 対応表(保存しない。RebuildNodeIndices で作る)
		std::unordered_map<Core::GUID, uint32_t> m_guidToIndex = {};	// GUID → 番号
		std::unordered_map<UINT, uint32_t> m_nameToIndex = {};		// 名前のハッシュ → 番号
	};
}
