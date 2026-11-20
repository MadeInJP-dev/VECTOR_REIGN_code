#pragma once

#include "Engine/GameObject/BaseObject/BaseObject.h"

#include "Application/Components/Attachment/WeaponMountComponent.h"
#include "Application/Object/Sequence/Core/SequenceBgm.h"
#include "Application/Game/Core/InputSettings.h"	// 戻るのキー(アクション)

namespace App::Object
{
	class PlayerSpawner;

	namespace Garage
	{
		class AttachmentPointList;
	}

	//======================================================================================
	// ガレージの進行役 : ガレージのシーンに一つ置く
	//
	// ホームの GARAGE ボタンから来る画面。出撃構成(GlobalGameContext::loadout)の武器を見て、付け替える。
	// 武器を選ぶ部分は子の AttachmentPointList(取り付け口ごとの項目・一覧・性能の板)が持ち、
	// ここはシーン全体にかかわるものだけを持つ :
	//
	//   ・カメラ : 全体では読み込んだときの位置と向き、項目を選んでいるときはその項目の目標値(CameraState)へ寄せる。
	//              カメラはシーンのカメラ(エンティティの GUID)を直接動かす
	//   ・戻る : 戻るボタンと戻るのアクション。項目を選んでいれば全体へ、全体ならホームへ
	//   ・引き出し線 : 全体のとき、取り付け口から各項目の箱まで。端が機体の動きについていくよう毎フレーム描く
	//   ・構え : 機体のアニメーターのパラメーター StanceWeight を書く。角度はアニメーターが持つ
	//   ・カーソル固定・BGM
	//
	// ・機体は入力で動かないよう、PlayerSpawner の Controllable を切って置くこと。
	//======================================================================================
	class GarageSequence final : public Engine::GameObject::BaseObject
	{
	public:

		/// <summary>
		/// 更新処理 : 戻る・武器を選ぶ部分・カメラ・構え・BGM
		/// </summary>
		/// <param name="a_context">オブジェクトの文脈</param>
		void Update(Engine::GameObject::ObjectContext& a_context) override;

		/// <summary>
		/// 描画処理 : 引き出し線(全体のときだけ)
		/// </summary>
		/// <param name="a_context">オブジェクトの文脈</param>
		void Draw(Engine::GameObject::ObjectContext& a_context) override;

		/// <summary>
		/// 解放処理 : カーソル固定を設定値へ戻す
		/// </summary>
		/// <param name="a_context">オブジェクトの文脈</param>
		void Release(Engine::GameObject::ObjectContext& a_context) override;

		/// <summary>
		/// 保存される設定を読み書きする
		/// </summary>
		/// <param name="a_ar">アーカイブ</param>
		/// <param name="a_context">オブジェクトの文脈</param>
		void Archive(Engine::Persistence::Archive& a_ar, Engine::GameObject::ObjectContext& a_context) override;

		/// <summary>
		/// 動かすカメラ(エンティティの GUID)。項目のインスペクターが今のカメラを写すのに使う
		/// </summary>
		/// <returns>カメラのエンティティの GUID</returns>
		const Core::GUID& GetCameraGUID() const { return m_cameraGUID; }

		//=======================================================================
		// エディター用
		//=======================================================================

		/// <summary>
		/// エディターでの名前
		/// </summary>
		/// <returns>"GarageSequence"</returns>
		const char* GetEditorName() const override { return "GarageSequence"; }

		/// <summary>
		/// インスペクター
		/// </summary>
		/// <param name="a_context">オブジェクトの文脈</param>
		void DrawInspector(Engine::GameObject::ObjectContext& a_context) override;

	private:

		//-------------------------------------------------------------------
		// 進行
		//-------------------------------------------------------------------

		/// <summary>
		/// 子から AttachmentPointList を探す
		/// </summary>
		/// <returns>無ければ nullptr</returns>
		Garage::AttachmentPointList* FindPointList() const;

		/// <summary>
		/// 戻るボタンへ「押されたら戻る」を差し込む(押されたことだけ覚えて次の更新で処理する)
		/// </summary>
		/// <param name="a_context">オブジェクトの文脈</param>
		void TryBindButtons(Engine::GameObject::ObjectContext& a_context);

		/// <summary>
		/// 戻る : 項目を選んでいれば全体へ、全体ならホームへ
		/// </summary>
		/// <param name="a_context">オブジェクトの文脈</param>
		/// <param name="a_pPointList">武器を選ぶ部分(無ければホームへ戻る)</param>
		void OnBack(Engine::GameObject::ObjectContext& a_context, Garage::AttachmentPointList* a_pPointList);

		//-------------------------------------------------------------------
		// 構え
		//-------------------------------------------------------------------

		/// <summary>
		/// 出した機体のアニメーターへ、構えを効かせるか(StanceWeight)を書く
		/// </summary>
		/// <param name="a_context">オブジェクトの文脈</param>
		/// <param name="a_pSpawner">機体を出したスポナー</param>
		void UpdateStance(Engine::GameObject::ObjectContext& a_context, const PlayerSpawner* a_pSpawner);

		//-------------------------------------------------------------------
		// カメラと画面
		//-------------------------------------------------------------------

		/// <summary>
		/// カメラを目標値へ寄せる(全体の構図、または選んでいる項目の目標値)
		/// </summary>
		/// <param name="a_context">オブジェクトの文脈</param>
		/// <param name="a_pPointList">武器を選ぶ部分(無ければ全体の構図)</param>
		void UpdateCamera(Engine::GameObject::ObjectContext& a_context, const Garage::AttachmentPointList* a_pPointList);

		/// <summary>
		/// 取り付け口のワールド座標。武器が付いていれば武器の位置
		/// </summary>
		/// <param name="a_context">オブジェクトの文脈</param>
		/// <param name="a_spawner">機体を出したスポナー</param>
		/// <param name="a_mount">取り付け口</param>
		/// <param name="a_outPos">ワールド座標</param>
		/// <returns>取れなければ false</returns>
		bool TryGetMountPos(Engine::GameObject::ObjectContext& a_context, const PlayerSpawner& a_spawner, Component::EWeaponMount a_mount, Math::Vector3& a_outPos) const;

		/// <summary>
		/// ワールド座標 → スクリーン(px, 左上原点)
		/// </summary>
		/// <param name="a_context">オブジェクトの文脈</param>
		/// <param name="a_world">ワールド座標</param>
		/// <param name="a_outScreen">スクリーン座標</param>
		/// <returns>カメラの後ろなら false</returns>
		bool WorldToScreen(Engine::GameObject::ObjectContext& a_context, const Math::Vector3& a_world, Math::Vector2& a_outScreen) const;

	private:

		//-------------------------------------------------------------------
		// 設定(保存される)
		//-------------------------------------------------------------------
		Core::GUID m_spawnerGUID = {};		// 機体を出す PlayerSpawner(オブジェクトの GUID)
		Core::GUID m_cameraGUID = {};		// 動かすカメラ(エンティティの GUID)
		Core::GUID m_homeSceneGUID = {};	// 戻る先(ホームのシーン)

		Core::GUID m_backButtonGUID = {};	// 戻る(寄り → 全体、全体 → ホーム)

		// 戻るのアクション(既定は Esc / 右クリック / B)。押すと戻るボタンと同じ
		Game::EGameAction m_backAction = Game::EGameAction::Back;

		// 全体の構図へ戻る速さ(指数減衰の係数)。寄るときの速さは項目ごと(CameraState::rate)
		float m_cameraRate = 5.0f;

		// 構え(仁王立ちで銃を構える)を効かせるか。中身はアニメーター(PlayerBase の FixedPose)が持つ
		bool m_isStanceEnabled = true;

		// 引き出し線
		float m_lineWidth = 2.0f;			// 太さ(px)
		Math::Color m_lineColor = { 0.4f, 0.85f, 1.0f, 0.9f };

		// ホームの間と同じく、カーソルの中央固定を切るか
		bool m_isReleaseCursorLock = true;

		//-------------------------------------------------------------------
		// 状態(保存しない)
		//-------------------------------------------------------------------
		bool m_isBound = false;				// 戻るボタンへ差し込み済みか
		bool m_isBackRequested = false;		// 戻るボタンが押された(次の更新で戻る)
		bool m_isLeaving = false;			// ホームへ戻るのを頼んだか

		// カメラ
		bool m_isCameraCaptured = false;	// 全体の構図(読み込んだときの位置と向き)を覚えたか
		Math::Vector3 m_overviewCamPos = {};
		Math::Quaternion m_overviewCamQuat = {};
		float m_overviewFocus = 10.0f;		// 全体のときのピントの距離
		Math::Vector3 m_camPos = {};
		Math::Quaternion m_camQuat = {};
		float m_camFocus = 10.0f;

		//-------------------------------------------------------------------
		// BGM
		//-------------------------------------------------------------------
		SequenceBgm m_bgm = {};
	};
}
