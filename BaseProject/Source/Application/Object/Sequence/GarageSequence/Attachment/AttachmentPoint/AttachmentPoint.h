#pragma once

#include "Engine/GameObject/BaseObject/BaseObject.h"

#include "Application/Components/Attachment/WeaponMountComponent.h"

namespace App::Object::Garage
{
	class AttachmentItemBase;

	/// <summary>
	/// この項目が選択された際のカメラの理想姿勢
	///
	/// これを目標値として移動する。選択中はこの姿勢のままで戻る際にはガレージシーケンスが持つ姿勢に移行する
	/// </summary>
	struct CameraState
	{
		Math::Vector3 pos = {};				// 座標(ワールド)
		Math::Quaternion rot = {};			// 回転(ワールド)

		float focusDistance = 5.0f;			// ピントの距離(m)
		float rate = 5.0f;					// この姿勢に来るまでの強さ(指数減衰の係数。大きいほど速い)
	};

	//======================================================================================
	// 選択できるアタッチメント項目(取り付け口1つ)
	//
	// 項目に属するアタッチメント一覧と現在ついているものを管理する。
	// シーンに置き、AttachmentPointList の子にする(リストは子から集める)。
	//
	// ・アイテムの種類(手 / 肩)は取り付け口で決まる。取り付け口を変えるとアイテムを作り直す。
	// ・今付いているものの正本は出撃構成(GlobalGameContext::loadout)。ここはそれを引いて覚えるだけ。
	// ・全体の画面では箱(UIButton)に今付いている武器を出す。飾り : "Slot"(取り付け口の名前)/ "Name" / "Icon"
	//======================================================================================
	class AttachmentPoint final : public Engine::GameObject::BaseObject
	{
	public:

		/// <summary>
		/// 開始処理 : アイテムのプレハブを読み、性能を引く
		/// </summary>
		/// <param name="a_context">オブジェクトの文脈</param>
		void Start(Engine::GameObject::ObjectContext& a_context) override;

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
		/// <returns>"AttachmentPoint"</returns>
		const char* GetEditorName() const override { return "AttachmentPoint"; }

		/// <summary>
		/// インスペクター : 取り付け口・箱・カメラの目標値・アイテムの一覧
		/// </summary>
		/// <param name="a_context">オブジェクトの文脈</param>
		void DrawInspector(Engine::GameObject::ObjectContext& a_context) override;

		//=======================================================================
		// アイテム
		//=======================================================================

		/// <summary>
		/// この項目が持つアイテムの数
		/// </summary>
		/// <returns>アイテムの数</returns>
		size_t GetItemCount() const { return m_upAttachmentItems.size(); }

		/// <summary>
		/// アイテムを番号で引く
		/// </summary>
		/// <param name="a_index">番号</param>
		/// <returns>範囲外なら nullptr</returns>
		const AttachmentItemBase* GetItem(size_t a_index) const;

		/// <summary>
		/// アイテムを作り直した回数。一覧や性能の板が持つアイテムのポインタを捨てる合図に使う
		/// </summary>
		/// <returns>作り直した回数</returns>
		uint32_t GetItemRevision() const { return m_itemRevision; }

		//=======================================================================
		// 今付いているもの
		//=======================================================================

		/// <summary>
		/// 出撃構成から今付いている武器を引き直す
		/// </summary>
		/// <param name="a_context">オブジェクトの文脈(出撃構成を引く)</param>
		void RefreshCurrent(Engine::GameObject::ObjectContext& a_context);

		/// <summary>
		/// 現在選択されているアイテム(一覧に無い武器・空なら nullptr)
		/// </summary>
		/// <returns>今付いているアイテム</returns>
		const AttachmentItemBase* GetCurrentItem() const { return m_pCurrentItem; }

		/// <summary>
		/// 今付いている武器のプレハブ(RefreshCurrent で引いたもの)
		/// </summary>
		/// <returns>武器のプレハブ。空なら無効</returns>
		const Core::GUID& GetCurrentWeaponGUID() const { return m_currentWeaponGUID; }

		/// <summary>
		/// アイテムを装備する : 出撃構成を書き換える(機体の武器はここでは付け替えない)
		/// </summary>
		/// <param name="a_context">オブジェクトの文脈(出撃構成を引く)</param>
		/// <param name="a_index">装備するアイテムの番号</param>
		/// <returns>装備を変えたら true(同じものなら false)</returns>
		bool Equip(Engine::GameObject::ObjectContext& a_context, size_t a_index);

		//=======================================================================
		// 箱とカメラ
		//=======================================================================

		/// <summary>
		/// 全体の画面の箱(押すとこの項目へ寄る)
		/// </summary>
		/// <returns>箱の UIButton の GUID</returns>
		const Core::GUID& GetBoxButtonGUID() const { return m_boxButtonGUID; }

		/// <summary>
		/// 箱に今付いている武器を出す
		/// </summary>
		/// <param name="a_context">オブジェクトの文脈</param>
		void RefreshBox(Engine::GameObject::ObjectContext& a_context);

		/// <summary>
		/// この項目が選択されたときのカメラの目標値
		/// </summary>
		/// <returns>カメラの目標値</returns>
		const CameraState& GetCameraState() const { return m_cameraState; }

		/// <summary>
		/// 取り付け口
		/// </summary>
		/// <returns>取り付け口</returns>
		Component::EWeaponMount GetMount() const { return m_mount; }

		/// <summary>
		/// 取り付け口の表示名("R-ARM" など)
		/// </summary>
		/// <returns>表示名</returns>
		const char* GetMountLabel() const;

		/// <summary>
		/// 肩の取り付け口か
		/// </summary>
		/// <returns>肩なら true</returns>
		bool IsShoulder() const;

	private:

		//-------------------------------------------------------------------
		// アイテム
		//-------------------------------------------------------------------

		/// <summary>
		/// 取り付け口の種類に合ったアイテムを1つ作る
		/// </summary>
		/// <returns>作ったアイテム</returns>
		std::unique_ptr<AttachmentItemBase> CreateItem() const;

		/// <summary>
		/// アイテムを今の取り付け口の種類で作り直す(中身は引き継ぐ)
		/// </summary>
		void RebuildItemKind();

		/// <summary>
		/// アイテムのプレハブを読み直し、今付いているものを引き直す
		/// </summary>
		/// <param name="a_context">オブジェクトの文脈</param>
		void ReloadItems(Engine::GameObject::ObjectContext& a_context);

		//-------------------------------------------------------------------
		// エディター用
		//-------------------------------------------------------------------

		/// <summary>
		/// カメラの目標値の編集と、寄って確かめる・今のカメラを写すボタン
		/// </summary>
		/// <param name="a_context">オブジェクトの文脈</param>
		void DrawCameraInspector(Engine::GameObject::ObjectContext& a_context);

		/// <summary>
		/// アイテムの一覧の編集(足す・消す・中身)
		/// </summary>
		/// <param name="a_context">オブジェクトの文脈</param>
		void DrawItemInspector(Engine::GameObject::ObjectContext& a_context);

	private:

		//-------------------------------------------------------------------
		// 設定(保存される)
		//-------------------------------------------------------------------

		// 取り付け口(アイテムの種類もこれで決まる)
		Component::EWeaponMount m_mount = Component::EWeaponMount::RightHand;

		// 選択する際の見た目 : 全体の画面の箱(UIButton)
		Core::GUID m_boxButtonGUID = {};

		// この項目が選択されたときのカメラの座標と姿勢
		CameraState m_cameraState = {};

		// この項目が持つアタッチメントアイテムリスト
		std::vector<std::unique_ptr<AttachmentItemBase>> m_upAttachmentItems = {};

		//-------------------------------------------------------------------
		// 状態(保存しない)
		//-------------------------------------------------------------------

		// 現在選択されているアイテム(m_upAttachmentItems の中を指す。一覧に無い武器なら nullptr)
		const AttachmentItemBase* m_pCurrentItem = nullptr;

		// 今付いている武器のプレハブ(一覧に無い武器でも名前を出すため)
		Core::GUID m_currentWeaponGUID = {};

		// アイテムを作り直した回数
		uint32_t m_itemRevision = 0;
	};
}
