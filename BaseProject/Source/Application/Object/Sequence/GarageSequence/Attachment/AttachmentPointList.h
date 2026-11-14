#pragma once

#include "Engine/GameObject/BaseObject/BaseObject.h"

namespace App::Object
{
	class PlayerSpawner;
}

namespace App::Object::Garage
{
	class AttachmentPoint;
	class AttachmentList;
	class PerformanceView;

	//======================================================================================
	// 選択できるアタッチメント項目を管理するリストクラス
	//
	// 全体(どの項目も選んでいない)と、項目を1つ選んで寄った状態を切り替える。
	// シーンに置き、GarageSequence の子にする。部品は自分の子から型で集める :
	//   AttachmentPoint(取り付け口ごとに1つ)/ AttachmentList(一覧。1つ)/ PerformanceView(性能の板。1つ)
	//
	// ・全体の画面では、全体の入れ物(箱をまとめた UI)を出し、各項目の箱へ今付いている武器を出す。
	//   箱を押すとその項目を選ぶ。
	// ・項目を選ぶと全体の入れ物を隠し、一覧と性能の板にその項目を流し込む。
	// ・毎フレームの処理は進行役(GarageSequence)が Tick で呼ぶ(スポナーを渡すため)
	//======================================================================================
	class AttachmentPointList final : public Engine::GameObject::BaseObject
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
		/// <returns>"AttachmentPointList"</returns>
		const char* GetEditorName() const override { return "AttachmentPointList"; }

		/// <summary>
		/// インスペクター : 全体の入れ物・集めた子・寄る項目の切り替え
		/// </summary>
		/// <param name="a_context">オブジェクトの文脈</param>
		void DrawInspector(Engine::GameObject::ObjectContext& a_context) override;

		//=======================================================================
		// 進行(GarageSequence が呼ぶ)
		//=======================================================================

		/// <summary>
		/// 更新 : 子を集め直し、箱への差し込み・選択の切り替え・一覧と性能の板を進める
		/// </summary>
		/// <param name="a_context">オブジェクトの文脈</param>
		/// <param name="a_pSpawner">機体を出したスポナー(無ければ機体の武器は付け替えない)</param>
		void Tick(Engine::GameObject::ObjectContext& a_context, PlayerSpawner* a_pSpawner);

		/// <summary>
		/// 項目を選ぶのを予約する(次の Tick で切り替える)。ボタンやインスペクターから呼ぶ
		/// </summary>
		/// <param name="a_pointGUID">選ぶ項目(AttachmentPoint)の GUID。無効なら全体へ戻る</param>
		void ReserveSelect(const Core::GUID& a_pointGUID);

		/// <summary>
		/// 項目を選んで寄っているか
		/// </summary>
		/// <returns>寄っていれば true</returns>
		bool IsZoom() const { return m_pSelectedPoint != nullptr; }

		/// <summary>
		/// 選んでいる項目
		/// </summary>
		/// <returns>全体なら nullptr</returns>
		const AttachmentPoint* GetSelectedPoint() const { return m_pSelectedPoint; }

		/// <summary>
		/// 集めた項目(Tick で集め直す)
		/// </summary>
		/// <returns>項目の一覧(子の並び順)</returns>
		const std::vector<AttachmentPoint*>& GetPoints() const { return m_pAttachmentPoints; }

	private:

		/// <summary>
		/// 子から部品を型で集め直す。項目が変わったら箱へ差し込み直す
		/// </summary>
		void CollectChildren();

		/// <summary>
		/// 箱のボタンへ「押されたらその項目を選ぶ」を差し込む
		/// </summary>
		/// <param name="a_context">オブジェクトの文脈</param>
		void TryBindButtons(Engine::GameObject::ObjectContext& a_context);

		/// <summary>
		/// 選ぶ項目を切り替える : 一覧を開け閉めし、全体の入れ物を出し分ける
		/// </summary>
		/// <param name="a_context">オブジェクトの文脈</param>
		/// <param name="a_pSpawner">機体を出したスポナー</param>
		/// <param name="a_pPoint">選ぶ項目。nullptr なら全体</param>
		void Select(Engine::GameObject::ObjectContext& a_context, PlayerSpawner* a_pSpawner, AttachmentPoint* a_pPoint);

		/// <summary>
		/// GUID から集めた項目を探す
		/// </summary>
		/// <param name="a_guid">項目の GUID</param>
		/// <returns>無ければ nullptr</returns>
		AttachmentPoint* FindPoint(const Core::GUID& a_guid) const;

		/// <summary>
		/// 全体の入れ物の表示を、今の状態に合わせる
		/// </summary>
		/// <param name="a_context">オブジェクトの文脈</param>
		void ApplyVisible(Engine::GameObject::ObjectContext& a_context);

		/// <summary>
		/// 箱を光らせ始める(装備を確定して全体へ戻ったとき、どの箱が変わったか分かるように)
		/// </summary>
		/// <param name="a_context">オブジェクトの文脈</param>
		/// <param name="a_pPoint">光らせる項目</param>
		void StartBoxFlash(Engine::GameObject::ObjectContext& a_context, const AttachmentPoint* a_pPoint);

		/// <summary>
		/// 箱の光りを進める(下地の濃さを強くしてから元へ戻す)
		/// </summary>
		/// <param name="a_context">オブジェクトの文脈</param>
		void UpdateBoxFlash(Engine::GameObject::ObjectContext& a_context);

	private:

		//-------------------------------------------------------------------
		// 設定(保存される)
		//-------------------------------------------------------------------
		Core::GUID m_overviewPanelGUID = {};	// 全体で出すもの(箱)をまとめた入れ物の UI

		//-------------------------------------------------------------------
		// 状態(保存しない)
		//-------------------------------------------------------------------

		// 子から集めた部品(Tick で集め直す。子の持ち主はオブジェクトマネージャー)
		std::vector<AttachmentPoint*> m_pAttachmentPoints = {};
		AttachmentList* m_pAttachmentList = nullptr;
		PerformanceView* m_pPerformanceView = nullptr;

		AttachmentPoint* m_pSelectedPoint = nullptr;	// 選んでいる項目(全体なら nullptr)

		bool m_hasSelectRequest = false;				// 選ぶ項目の予約があるか
		Core::GUID m_requestedPointGUID = {};			// 予約された項目(無効なら全体)

		std::vector<Core::GUID> m_boundPointGUIDVec = {};	// 箱へ差し込んだときの項目の並び(変わったら差し込み直す)
		bool m_isBound = false;							// 箱へ差し込み済みか
		bool m_isStarted = false;						// 最初の Tick を済ませたか
		bool m_isBoxDirty = true;						// 箱の中身を出し直すか(装備を変えた・読み込んだ)

		Core::GUID m_flashBoxGUID = {};					// 光らせている箱(無効なら光らせていない)
		float m_flashTime = 0.0f;						// 光らせ始めてからの時間(秒)
		float m_flashBaseAlpha = 0.0f;					// 箱の下地の元の濃さ(終わったら戻す)
	};
}
