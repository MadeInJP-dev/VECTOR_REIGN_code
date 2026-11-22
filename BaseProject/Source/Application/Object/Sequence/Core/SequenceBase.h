#pragma once

#include "Engine/GameObject/BaseObject/BaseObject.h"
#include "Engine/Scene/SceneManager/SceneManager.h"	// ESceneChangeType
#include "Application/Game/Core/InputSettings.h"		// 戻るのキー(アクション)
#include "Application/Object/ObjectPicker.h"
#include "Application/Object/UI/Widget/UIButton/UIButton.h"

namespace App::Object
{
	//======================================================================================
	// 進行役(メニューの画面を回すもの)の土台
	//
	// タイトル・ホーム・ガレージ・ポーズ・リザルト・クレジット・ロードの進行役が継承する。
	// ステージの流れ(SceneSequence)は役割が違うので継承しない。
	//
	// 土台が受け持つもの(継承先は Update の先頭で SequenceBase::Update を呼ぶ):
	//   ・ボタンへの差し込み … シーンのオブジェクトがそろった最初の更新で、1回だけ BindButtons を呼ぶ。
	//                          継承先は BindButton で「この GUID のボタンが押されたらこれ」を並べる
	//   ・戻る             … 戻るのキーか RequestBack(戻るボタン)で、まず UIManager::Back で
	//                          一番上のパネル(戻るで閉じる UIScreen)を閉じ、閉じるものが無ければ OnBack を呼ぶ
	//   ・離れる予約       … ReserveScene / ReserveQuitGame。離れると決めた後は、遷移も戻るも受けない
	//                          (連打で何度も積まないように)
	//
	// 保存値は持たない。戻るのキー・BGM・カーソルの固定などは、これまでどおり継承先が持って保存する
	// (土台へ移すと保存の並びが変わり、全シーンの保存し直しが要るため)
	//======================================================================================
	class SequenceBase : public Engine::GameObject::BaseObject
	{
	public:

		// 継承されるうえに Cast の行き先にもなるので、型の連鎖に載せる
		ENGINE_TYPE_CHAIN_BASE(SequenceBase, Engine::GameObject::BaseObject);

		/// <summary>
		/// 更新処理 : ボタンを1回だけ差し込み、戻るを受ける
		/// </summary>
		/// <remarks>継承先で持つ場合は、先頭で SequenceBase::Update を呼ぶこと</remarks>
		void Update(Engine::GameObject::ObjectContext& a_context) override;

		// 戻るボタンから : 次の更新で戻るを行う(キーと同じ順に、まずパネルを閉じる)
		void RequestBack() { m_isBackRequested = true; }

		// 離れる(別のシーンへ移る・終了する)と決めたか
		bool IsLeaving() const { return m_isLeaving; }

	protected:

		//-----------------------------------------------------------------------
		// 継承先が差し替えるもの
		//-----------------------------------------------------------------------

		// ボタンへ押されたときの処理を差し込む(シーンがそろった最初の更新で1回だけ)
		virtual void BindButtons(Engine::GameObject::ObjectContext& /*a_context*/) {}

		// 戻る : UIManager::Back で閉じるパネルが無かったときに呼ばれる
		virtual void OnBack(Engine::GameObject::ObjectContext& /*a_context*/) {}

		// 戻る先があるか(パネル以外 : セレクトからトップへ、など)。操作説明の「戻る」の出し入れに使う
		virtual bool HasBackTarget(const Engine::GameObject::ObjectContext& /*a_context*/) const { return false; }

		// 戻るを受け付けるか(タイトルのように戻る先が無い画面は false)
		virtual bool IsBackEnabled() const { return true; }

		// 戻るのキー(継承先が保存しているもの)
		virtual Game::EGameAction GetBackAction() const { return Game::EGameAction::Back; }

		//-----------------------------------------------------------------------
		// 継承先から使うもの
		//-----------------------------------------------------------------------

		/// <summary>
		/// ボタンへ押されたときの処理を差し込む(BindButtons の中で使う)
		/// </summary>
		/// <param name="a_guid">ボタンの GUID(空なら何もしない)</param>
		/// <param name="a_label">見つからないときの知らせに出す設定の名前</param>
		/// <param name="a_onClick">押し切られた瞬間に1回だけ呼ぶ処理</param>
		/// <returns>差し込んだボタン(見つからなければ nullptr)</returns>
		/// <remarks>
		/// 見つからないときは知らせるだけで待たない。シーンのオブジェクトは読み込みの時点で全部できているので、
		/// ここで引けないものは消したボタンを指したままの設定漏れ(待つと残りのボタンまで押せなくなる)
		/// </remarks>
		UIButton* BindButton(Engine::GameObject::ObjectContext& a_context, const Core::GUID& a_guid, const char* a_label, std::function<void()> a_onClick);

		/// <summary>
		/// シーンの切り替えを頼む
		/// </summary>
		/// <param name="a_sceneGUID">行き先のシーン(Pop なら使わない)</param>
		/// <param name="a_type">切り替え方。Push(重ねる)以外は、このシーンを離れたものとして以後の遷移・戻るを受けない</param>
		/// <param name="a_label">行き先が空のときの知らせに出す名前</param>
		/// <returns>頼めたら true(もう離れると決めている・行き先が空・シーンマネージャーが無いなら false)</returns>
		bool ReserveScene(Engine::GameObject::ObjectContext& a_context, const Core::GUID& a_sceneGUID, Engine::Scene::ESceneChangeType a_type, const char* a_label);

		/// <summary>
		/// アプリを閉じる(起動モードによらない)
		/// </summary>
		/// <returns>頼めたら true</returns>
		bool ReserveQuitGame(Engine::GameObject::ObjectContext& a_context);

		/// <summary>
		/// 戻れるか : 閉じられるパネルがあるか、継承先の戻る先があるか
		/// </summary>
		/// <remarks>操作説明(ControllNavigation)の「戻る」を出すかに使う</remarks>
		bool CanGoBack(const Engine::GameObject::ObjectContext& a_context) const;

		// ボタンへ差し込み済みか
		bool IsBound() const { return m_isBound; }

		// 次の更新でボタンへ差し込み直す(エディターで指すボタンを替えたとき)
		void RequestRebind() { m_isBound = false; }

		/// <summary>
		/// 自分を持っているマネージャーの束(ObjectContext)
		/// </summary>
		/// <remarks>ボタンへ差し込んだ処理(コールバック)の中から ReserveScene などを呼ぶとき用。シーンに居る間だけ使える</remarks>
		Engine::GameObject::ObjectContext& RefContext() const;

	private:

		// 戻るのキーか戻るボタンが押されていれば、パネル → 継承先の順に戻る
		void UpdateBack(Engine::GameObject::ObjectContext& a_context);

	private:

		bool m_isBound = false;				// BindButtons を呼んだか
		bool m_isLeaving = false;			// 離れると決めたか(二重に頼まないため)
		bool m_isBackRequested = false;		// 戻るボタンが押された(次の更新で戻る)
	};
}
