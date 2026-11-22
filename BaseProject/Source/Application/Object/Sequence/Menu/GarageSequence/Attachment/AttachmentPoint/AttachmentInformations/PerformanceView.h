#pragma once

#include "Engine/GameObject/BaseObject/BaseObject.h"

#include "Application/Object/Sequence/Menu/GarageSequence/Attachment/AttachmentPoint/AttachmentItem/AttachmentItemBase.h"

namespace App::Object::Garage
{
	class AttachmentPoint;

	//======================================================================================
	// 現在のホバーされているアタッチメントのパフォーマンスを出す。
	//
	// 肩、手にもつアタッチメントごとにデータは違うので、ここでは表示する場所と配列を用意して、
	// 詳細な情報は、アイテムごとに流し込まれて決める
	//
	// ・シーンに1つ置き、AttachmentPointList の子にする。性能の板(UI 1枚)を GUID で指す。
	// ・カーソルが乗っているアイテム(無ければ装備中のもの)を出し、装備中のものの棒を重ねて見比べられるようにする。
	//   棒は開いている項目のアイテムの中で一番よい値を満タンにした長さ。出すものが変わると、今の長さからなめらかに伸び縮みする。
	// ・飾り : "StatName"(武器名)/ "StatMode"(撃ち方)/ "StatDesc"(説明)/ 項目ごとに
	//   "StatLabel0〜4"(項目名)/ "StatValue0〜4"(値)/ "StatBarBg0〜4"(棒の枠。この幅が満タン)/
	//   "StatBar0〜4"(棒)/ "StatEquip0〜4"(装備中の武器の棒)
	//======================================================================================
	class PerformanceView final : public Engine::GameObject::BaseObject
	{
	public:

		/// <summary>
		/// 保存される設定を読み書きする
		/// </summary>
		/// <param name="a_ar">アーカイブ</param>
		/// <param name="a_context">オブジェクトの文脈</param>
		void Archive(Engine::Persistence::Archive& a_ar, Engine::GameObject::ObjectContext& a_context) override;

		//=======================================================================
		// エディター用
		//=======================================================================

		/// <summary>
		/// エディターでの名前
		/// </summary>
		/// <returns>"PerformanceView"</returns>
		const char* GetEditorName() const override { return "PerformanceView"; }

		/// <summary>
		/// インスペクター : 性能の板
		/// </summary>
		/// <param name="a_context">オブジェクトの文脈</param>
		void DrawInspector(Engine::GameObject::ObjectContext& a_context) override;

		//=======================================================================
		// 進行(AttachmentPointList が呼ぶ)
		//=======================================================================

		/// <summary>
		/// 性能を出す。出すものが変わったときだけ書き直す
		/// </summary>
		/// <param name="a_context">オブジェクトの文脈</param>
		/// <param name="a_pPoint">開いている項目。nullptr なら何もしない(次に出すときに書き直す)</param>
		/// <param name="a_pHoverItem">カーソルが乗っているアイテム。nullptr なら装備中のものを出す</param>
		void Show(Engine::GameObject::ObjectContext& a_context, const AttachmentPoint* a_pPoint, const AttachmentItemBase* a_pHoverItem);

	private:

		/// <summary>
		/// 棒の満タン(開いている項目のアイテムの中で一番よい値)を出し直す
		/// </summary>
		void RebuildRange();

		/// <summary>
		/// 棒の長さ(0〜1)
		/// </summary>
		/// <param name="a_kind">項目の決まりを引くアイテム(小さいほどよい項目か)</param>
		/// <param name="a_row">項目の番号</param>
		/// <param name="a_value">値</param>
		/// <returns>長さの割合</returns>
		float CalcRatio(const AttachmentItemBase& a_kind, size_t a_row, float a_value) const;

		/// <summary>
		/// 板へ書き込む(文字はすぐ、棒は目標の長さだけ決める)
		/// </summary>
		/// <param name="a_context">オブジェクトの文脈</param>
		void Write(Engine::GameObject::ObjectContext& a_context);

		/// <summary>
		/// 棒の長さを目標へ近づけて書く(動いている間だけ)
		/// </summary>
		/// <param name="a_context">オブジェクトの文脈</param>
		void UpdateBars(Engine::GameObject::ObjectContext& a_context);

	private:

		//-------------------------------------------------------------------
		// 設定(保存される)
		//-------------------------------------------------------------------
		Core::GUID m_statPanelGUID = {};	// 性能の板(UI 1枚)

		//-------------------------------------------------------------------
		// 状態(保存しない)
		//-------------------------------------------------------------------
		const AttachmentPoint* m_pPoint = nullptr;			// 出している項目
		uint32_t m_itemRevision = 0;						// その項目のアイテムを作り直した回数

		const AttachmentItemBase* m_pHoverItem = nullptr;	// 現在表示中のアイテム
		const AttachmentItemBase* m_pCurrentItem = nullptr;	// 現在装備しているアイテム
		bool m_isDirty = true;								// 書き直すか

		// 棒の満タン(一番大きい値 / 小さいほどよい項目は一番小さい値)
		std::array<float, AttachmentStats::ROW_COUNT> m_maxArray = {};
		std::array<float, AttachmentStats::ROW_COUNT> m_minArray = {};

		// 棒の長さ(0〜1) : 目標と、今出している長さ
		std::array<float, AttachmentStats::ROW_COUNT> m_barGoalArray = {};
		std::array<float, AttachmentStats::ROW_COUNT> m_barShownArray = {};
		std::array<float, AttachmentStats::ROW_COUNT> m_equipGoalArray = {};
		std::array<float, AttachmentStats::ROW_COUNT> m_equipShownArray = {};
		bool m_isBarMoving = false;	// 棒が目標へ向かっている最中か
	};
}
