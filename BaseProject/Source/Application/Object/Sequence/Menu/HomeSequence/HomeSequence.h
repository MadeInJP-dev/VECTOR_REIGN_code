#pragma once

#include "Application/Object/Sequence/Core/SequenceBase.h"
#include "Application/Object/Sequence/Core/SequenceBgm.h"
#include "Application/Game/Core/InputSettings.h"	// 戻るのキー(アクション)

namespace App::Object
{
	class MissionSelect;
	class UIScreen;

	//==============================================================================
	// ホーム画面のモード
	//==============================================================================
	enum class EHomeMode : uint32_t
	{
		Home = 0,		// トップ : ミッションセレクト / ガレージ のボタンだけ
		MissionSelect,	// ミッションセレクトを開いている
	};

	//==============================================================================
	/// ホーム画面の進行役 : シーンに一つ置く
	/// </summary>
	/// <remarks>
	/// タイトルから来る画面。持っているのは「今どこを見ているか」だけで、
	/// 中身は他のオブジェクトへ任せる。
	///
	///   トップ           : ミッションセレクト / 倉庫 のボタンを出す
	///   ミッションセレクト : 覚えておいたオブジェクトを出す(MissionSelect など)
	///
	/// ・ボタン(UIButton)はシーンへ置いて GUID で引く
	///     押されて何をするかはここが差し込むので、ボタン側はホームの知識を持たない。
	///
	/// ・「押したら出すオブジェクト」は配列で覚える
	///     以前はステージ一覧をここが直接並べて描いていたが、それだと縦一列にしか
	///     並べられず、項目ごとに見た目を変えることもできなかった。
	///     いまは出すものを GUID の配列で持つだけにして、一覧の作りは
	///     出される側(MissionSelect)へ寄せてある。
	///     出す相手は UI でも進行役でもよい(BaseObject::SetVisible を通す)。
	///
	/// ・出し分けは SetVisible
	///     オブジェクトを作り直さずに表示だけ切り替える。
	///     非表示のUIは描画も入力も止まるので、裏で押せてしまうことがない。
	///     切り替えはボタンのコールバックからその場で行うので、押した瞬間に出る。
	///
	/// ・ガレージのボタン(保存名は旧来の Warehouse のまま)
	///     押すとガレージのシーンへ切り替える。シーンが未設定なら押せない状態(灰色)にする。
	///
	/// ・左上のメニュー(SideMenu)のボタン : 設定 / クレジット / タイトルへ戻る / ゲームを終了
	///     設定とクレジットはホームの上へ重ね(Push)、閉じるのは重ねたシーンの側(Pop)。
	///     開閉は SideMenu が持ち、押されて何をするかはここが差し込む。
	///     ゲームの終了は、起動モード(エディターの有無)によらずアプリを閉じる。
	///
	/// ・戻る(BackAction。既定は Esc / 右クリック / B)
	///     手前にあるものから1つ閉じる。左上のメニュー・出撃の確認はパネル(UIScreen)なので
	///     土台(SequenceBase)が UIManager::Back で閉じ、残りの「ミッションセレクト → トップ」をここ(OnBack)が行う。
	///     パネルになっていない旧シーンでも同じ順に閉じるよう、OnBack はメニュー・確認も見る。トップでは何もしない。
	///
	/// ・操作説明(ControllNavigation)
	///     今できる操作だけを出すよう、決定・戻るの項目を毎フレーム出し入れする。
	///     決定はキーで項目を選べる場所(UINavigationGroup を置いたトップとメニュー)だけ。
	//==============================================================================
	class HomeSequence : public SequenceBase
	{
	public:

		// 更新処理 : カーソル固定の解除・操作説明・BGM(ボタンへの差し込みと戻るは SequenceBase)
		void Update(Engine::GameObject::ObjectContext& a_context) override;

		// 解放処理 : カーソル固定を設定値へ戻す
		void Release(Engine::GameObject::ObjectContext& a_context) override;

		// アーカイブ
		void Archive(Engine::Persistence::Archive& a_ar, Engine::GameObject::ObjectContext& a_context) override;

		//-----------------------------------------------------------------------
		// エディター用
		//-----------------------------------------------------------------------

		// ヒエラルキー/インスペクター表示名
		const char* GetEditorName() const override { return "HomeSequence"; }

		// インスペクター : ボタンと出し分けの設定
		void DrawInspector(Engine::GameObject::ObjectContext& a_context) override;

	protected:

		// ボタンへ押下時の処理を差し込む(SequenceBase が最初の更新で1回だけ呼ぶ)
		void BindButtons(Engine::GameObject::ObjectContext& a_context) override;

		// 戻る : パネルで閉じるものが無かったとき。ミッションセレクトならトップへ
		void OnBack(Engine::GameObject::ObjectContext& a_context) override;

		// 戻る先があるか : メニュー・出撃の確認が開いている、またはミッションセレクトを見ている
		bool HasBackTarget(const Engine::GameObject::ObjectContext& a_context) const override;

		// 戻るのキー(保存している値)
		Game::EGameAction GetBackAction() const override { return m_backAction; }

	private:

		// 見ている場所を切り替える(表示の出し分けもここで行う)
		void SetMode(EHomeMode a_mode, Engine::GameObject::ObjectManager* a_pObjectManager);

		// 今のモードに合わせて表示を切り替える
		void ApplyVisible(Engine::GameObject::ObjectManager* a_pObjectManager);

		/// <summary>
		/// 1つ出し入れする。パネルの中にある UI はパネルの開け閉めに任せて飛ばす
		/// </summary>
		/// <param name="a_pScreen">このモードのパネル(無ければ nullptr。そのときは必ず出し入れする)</param>
		void SetVisibleOutsideScreen(Engine::GameObject::BaseObject* a_pObject, bool a_isVisible, const UIScreen* a_pScreen) const;

		// パネルを開く・閉じる(UIManager を通して積み重ねの一番上へ。UIManager が無ければ表示だけ)
		void SetScreenOpen(UIScreen& a_screen, bool a_isOpen);

		// 操作説明の決定・戻るを、今できるかどうかで出し入れする
		void UpdateControllNavigation(Engine::GameObject::ObjectContext& a_context);

		// ミッションセレクトで出すもの(MissionObjects)の中から MissionSelect を引く(無ければ nullptr)
		MissionSelect* FindMissionSelect(Engine::GameObject::ObjectManager* a_pObjectManager) const;

	private:

		//-------------------------------------------------------------------
		// 設定(保存される) : ボタン
		//-------------------------------------------------------------------
		Core::GUID m_missionSelectButtonGUID = {};	// トップ : ミッションセレクトを開く
		Core::GUID m_warehouseButtonGUID     = {};	// トップ : ガレージ(保存名は旧来の Warehouse のまま)
		Core::GUID m_backButtonGUID          = {};	// セレクト : トップへ戻る(任意)

		//-------------------------------------------------------------------
		// 設定(保存される) : 左上のメニュー(SideMenu の中のボタン)。どれも任意
		//-------------------------------------------------------------------
		Core::GUID m_optionButtonGUID = {};		// 設定画面を重ねる
		Core::GUID m_titleButtonGUID  = {};		// タイトルへ戻る
		Core::GUID m_quitButtonGUID   = {};		// ゲームを終了する
		Core::GUID m_optionSceneGUID  = {};		// 設定画面のシーン(Push で重ねる)
		Core::GUID m_titleSceneGUID   = {};		// タイトルのシーン(Replace で切り替える)
		Core::GUID m_garageSceneGUID  = {};		// ガレージのシーン(Replace で切り替える)
		Core::GUID m_creditButtonGUID = {};		// クレジットを重ねる
		Core::GUID m_creditSceneGUID  = {};		// クレジットのシーン(Push で重ねる)

		//-------------------------------------------------------------------
		// 設定(保存される) : 出し分け
		//-------------------------------------------------------------------
		// トップでだけ出すもの(背景・ロゴ・見出しなど)
		std::vector<Core::GUID> m_homeUIGUIDVec = {};

		// ミッションセレクトボタンを押したときに出すもの
		// (MissionSelect 本体のほか、専用の背景なども並べられる)
		std::vector<Core::GUID> m_missionObjectGUIDVec = {};

		// トップとミッションセレクトのパネル(UIScreen)。どちらも任意。
		// 指していれば、モードの切り替えはパネルの開け閉めで行い、パネルの中にある UI は1つずつ出し入れしない
		// (上の一覧やボタンのうち、パネルの中の UI は飛ばす。パネルの外のものと UI でない部品はこれまでどおり出し入れする)
		Core::GUID m_topScreenGUID = {};
		Core::GUID m_missionSelectScreenGUID = {};

		//-------------------------------------------------------------------
		// 設定(保存される) : ふるまい
		//-------------------------------------------------------------------
		// ガレージのボタンを押せる状態にするか(シーンが未設定なら、立っていても押せない)
		bool m_isWarehouseInteractable = false;

		// ホームの間はカーソルの中央固定を切るか(固定したままだと狙えない)
		bool m_isReleaseCursorLock = true;

		// 戻るのアクション
		Game::EGameAction m_backAction = Game::EGameAction::Back;

		//-------------------------------------------------------------------
		// 設定(保存される) : 戻るで閉じる相手と、操作説明。どれも任意
		//-------------------------------------------------------------------
		Core::GUID m_sideMenuGUID = {};				// 左上のメニュー(開いていれば戻るで閉じる)
		Core::GUID m_controllNavigationGUID = {};	// 画面下部の操作説明

		//-------------------------------------------------------------------
		// 状態(保存しない)
		//-------------------------------------------------------------------
		EHomeMode m_mode = EHomeMode::Home;	// 今見ている場所

		//-------------------------------------------------------------------
		// BGM
		//-------------------------------------------------------------------
		SequenceBgm m_bgm = {};
	};
}
