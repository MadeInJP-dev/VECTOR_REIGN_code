#pragma once

#include "Engine/GameObject/BaseObject/BaseObject.h"

#include "Application/Object/Sequence/Menu/GarageSequence/Common/WeaponSwapMotion.h"

namespace App::Object
{
	class PlayerSpawner;
}

namespace App::Object::Garage
{
	class AttachmentPoint;
	class AttachmentItemBase;

	//======================================================================================
	// アタッチメントポイントを選択した際に出てくるポイントに所属するアタッチメント一覧
	//
	// 選択中アイテムは左上に斜めで帯が出て選択中とわかるようにする
	// アイテムはホバーされると付け替えられ、性能と説明が出てくる。
	// アイテムをクリックすると選択され装備中アイテムが変わり、全体へ戻る
	//
	// ・シーンに1つ置き、AttachmentPointList の子にする。開いた項目(AttachmentPoint)の中身を流し込む。
	// ・一覧のボタン(UIButton)は並べる数の上限ぶんシーンに置き、GUID で指す。足りない分は隠す。
	//   飾り : "Name"(武器名)/ "Icon"(画像)/ "Bg"(下地。装備中だけ濃い)/ "Equipped"(装備中の帯。装備中だけ出す)
	// ・ホバーで機体の武器を付け替えて見せ、外れたら装備中の武器へ戻す(出撃構成は変えない)。
	//   押すと装備し(出撃構成を書き換える)、全体へ戻る。装備中のものを押したときも変えずに戻る。
	//   乗せる = 試しに付けて見せる(仮決定) / 押す = 確定して全体へ / 戻る = 変えずに全体へ、の3つにしてある
	// ・付け替えは一瞬で入れ替えず、古い武器が抜けて新しい武器が収まる動きを見せる(WeaponSwapMotion)
	//======================================================================================
	class AttachmentList final : public Engine::GameObject::BaseObject
	{
	public:

		/// <summary>
		/// 保存される設定を読み書きする
		/// </summary>
		/// <param name="a_ar">アーカイブ</param>
		/// <param name="a_context">オブジェクトの文脈</param>
		void Archive(Engine::Persistence::Archive& a_ar, Engine::GameObject::ObjectContext& a_context) override;

		/// <summary>
		/// 解放 : 付け替えの動きを終わらせる
		/// </summary>
		/// <param name="a_context">オブジェクトの文脈</param>
		void Release(Engine::GameObject::ObjectContext& a_context) override;

		//=======================================================================
		// エディター用
		//=======================================================================

		/// <summary>
		/// エディターでの名前
		/// </summary>
		/// <returns>"AttachmentList"</returns>
		const char* GetEditorName() const override { return "AttachmentList"; }

		/// <summary>
		/// インスペクター : 入れ物・見出し・一覧のボタン
		/// </summary>
		/// <param name="a_context">オブジェクトの文脈</param>
		void DrawInspector(Engine::GameObject::ObjectContext& a_context) override;

		//=======================================================================
		// 進行(AttachmentPointList が呼ぶ)
		//=======================================================================

		/// <summary>
		/// 項目の一覧を開く : 入れ物を出し、中身を流し込む
		/// </summary>
		/// <param name="a_context">オブジェクトの文脈</param>
		/// <param name="a_point">開く項目</param>
		void Open(Engine::GameObject::ObjectContext& a_context, AttachmentPoint& a_point);

		/// <summary>
		/// 一覧を閉じる : 機体の武器を装備中のものへ戻し、入れ物を隠す
		/// </summary>
		/// <param name="a_context">オブジェクトの文脈</param>
		/// <param name="a_pSpawner">機体を出したスポナー(無ければ武器は戻さない)</param>
		void Close(Engine::GameObject::ObjectContext& a_context, PlayerSpawner* a_pSpawner);

		/// <summary>
		/// 更新 : ボタンへの差し込み・ホバーでの付け替え・押された項目の装備
		/// </summary>
		/// <param name="a_context">オブジェクトの文脈</param>
		/// <param name="a_pSpawner">機体を出したスポナー(無ければ機体の武器は付け替えない)</param>
		/// <returns>項目が押されたら true(装備が変わらなかったときも true。押したら全体へ戻すため)</returns>
		bool Tick(Engine::GameObject::ObjectContext& a_context, PlayerSpawner* a_pSpawner);

		/// <summary>
		/// カーソルが乗っているアイテム
		/// </summary>
		/// <returns>乗っていなければ nullptr</returns>
		const AttachmentItemBase* GetHoverItem() const { return m_pHoverItem; }

		/// <summary>
		/// 開いている項目
		/// </summary>
		/// <returns>閉じていれば nullptr</returns>
		const AttachmentPoint* GetOpenPoint() const { return m_pPoint; }

	private:

		/// <summary>
		/// 一覧のボタンへ押下時の処理を差し込む(押された番号を覚えるだけ)
		/// </summary>
		/// <param name="a_context">オブジェクトの文脈</param>
		void TryBindButtons(Engine::GameObject::ObjectContext& a_context);

		/// <summary>
		/// 見出しと一覧のボタンへ中身を流し込む
		/// </summary>
		/// <param name="a_context">オブジェクトの文脈</param>
		void Refresh(Engine::GameObject::ObjectContext& a_context);

		/// <summary>
		/// カーソルが乗っているボタンの番号を探す
		/// </summary>
		/// <param name="a_context">オブジェクトの文脈</param>
		/// <returns>乗っていなければ SIZE_MAX</returns>
		size_t FindHoverIndex(Engine::GameObject::ObjectContext& a_context) const;

		/// <summary>
		/// 機体の武器を、見せたい武器(ホバー中のもの、無ければ装備中のもの)に合わせる
		/// </summary>
		/// <param name="a_context">オブジェクトの文脈</param>
		/// <param name="a_pSpawner">機体を出したスポナー</param>
		/// <param name="a_weaponGUID">見せたい武器のプレハブ</param>
		void ShowWeapon(Engine::GameObject::ObjectContext& a_context, PlayerSpawner* a_pSpawner, const Core::GUID& a_weaponGUID);

		/// <summary>
		/// 入れ物の表示を変える
		/// </summary>
		/// <param name="a_context">オブジェクトの文脈</param>
		/// <param name="a_isVisible">出すなら true</param>
		void SetPanelVisible(Engine::GameObject::ObjectContext& a_context, bool a_isVisible);

	private:

		//-------------------------------------------------------------------
		// 設定(保存される)
		//-------------------------------------------------------------------
		Core::GUID m_listPanelGUID = {};					// ベースとなる部分のUI(一覧をまとめた入れ物)
		Core::GUID m_titleGUID = {};						// 見出し("Title" に取り付け口の名前を出す)
		std::vector<Core::GUID> m_itemButtonGUIDVec = {};	// リストのアイテムごとのUI(UIButton)。並べる数の上限

		//-------------------------------------------------------------------
		// 状態(保存しない)
		//-------------------------------------------------------------------
		AttachmentPoint* m_pPoint = nullptr;				// 開いている項目
		uint32_t m_itemRevision = 0;						// 開いた項目のアイテムを作り直した回数(変わったら流し込み直す)

		const AttachmentItemBase* m_pHoverItem = nullptr;	// カーソルが乗っているアイテム
		Core::GUID m_shownWeaponGUID = {};					// 機体に今付けて見せている武器
		bool m_isShowingWeapon = false;						// 機体の武器をここが付け替えているか(閉じるときに戻す)

		bool m_isBound = false;								// ボタンへ差し込み済みか
		size_t m_clickedIndex = SIZE_MAX;					// 押されたボタンの番号(次の更新で装備する)

		WeaponSwapMotion m_swapMotion = {};					// 付け替えの動き
	};
}
