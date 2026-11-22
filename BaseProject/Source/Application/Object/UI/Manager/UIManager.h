#pragma once

#include "Engine/GameObject/ObjectHierarchy/ObjectHierarchy.h"	// ObjectHandle
#include "Engine/ECS/World/ResourceStore/ResourceTraits.h"

namespace Engine::GameObject
{
	class ObjectManager;
	class BaseObject;
	struct ObjectContext;
}

namespace App::Object
{
	class UIBase;
	class UIScreen;

	//======================================================================================
	// 画面全体の UI を見る係(ワールドリソース。ワールド = シーンごとに1つ)
	//
	// ・一覧 : 置いてある UI(UIBase の系統)は Awake で名乗り、Release で外れる。
	//   持つのはハンドルだけで、実体はいつも ObjectManager から引き直す
	//   (消えた UI を指していても、引けなければ飛ばすだけで済む)。
	//
	// ・Z順 : 手前からの並び(CollectFrontToBack)は描画と同じ決まりで作る。
	//   画面での Z順(親込みの layer)が大きいほど手前、同じ値ならヒエラルキーで後に回る(後に描かれる)ほうが手前。
	//   当たり判定もエディターでの選択も、この並びを手前から見る。
	//
	// ・当たり判定 : カーソルを受け取る UI を、1フレームに1回だけここで決める(ResolveCursor)。
	//   各 UI に「受け付けるか・内側か・押している最中か」を聞き、
	//   押している最中のものがあればそれ、無ければ手前から見て最初に内側だったものが受け取る。
	//   遮るだけの UI(UIElement の BlockCursor)が勝ったときは、誰も反応しない。
	//   決めるのは UISelectable::Update の頭(全員の PreUpdate が済んだ後)。順番に関係なく同じ答えになる。
	//
	// ・パネル : 開いているパネル(UIScreen)を開いた順に積み重ねて持つ。
	//   一番上のモーダルのパネルが開いている間、その中に無い UI はカーソルを受け取らない
	//   (項目移動グループも動かない。UINavigationGroup が IsBlockedByModal を見る)。
	//   戻る(Back)は、戻るで閉じるパネルのうち一番上のものを閉じる。
	//
	// ワールドごとに置くので、重ねたシーン(ポーズ・設定画面)の UI とは混ざらない。
	// 計画は 資料/環境/UI_REFACTORING_PLAN.md
	//======================================================================================
	class UIManager
	{
	public:

		/// <summary>
		/// UI を一覧へ足す(UIBase::Awake から)
		/// </summary>
		/// <param name="a_objectManager">UI を持っているマネージャー。実体を引き直すときに使う</param>
		/// <param name="a_handle">足す UI のハンドル</param>
		/// <remarks>同じ UI を2回足しても1つにまとまる</remarks>
		void Register(Engine::GameObject::ObjectManager& a_objectManager, const Engine::GameObject::ObjectHandle& a_handle);

		/// <summary>
		/// UI を一覧から外す(UIBase::Release から)
		/// </summary>
		/// <param name="a_handle">外す UI のハンドル。一覧に無ければ何もしない</param>
		void Unregister(const Engine::GameObject::ObjectHandle& a_handle);

		// 一覧に載っている UI の数(もう消えたものを指していても数える)
		size_t GetCount() const { return m_handles.size(); }

		/// <summary>
		/// 一覧の UI を、画面で手前にあるものから順に並べて返す
		/// </summary>
		/// <param name="a_outUIs">並べた先(中身は捨ててから入れる)。引けなかったものは入らない</param>
		/// <remarks>
		/// 並びは描画と同じ : 画面での Z順(CalcWorldTransform の layer)の大きい順、
		/// 同じ値ならヒエラルキーの更新の並び(根 → 子 → 孫)で後のほうが手前
		/// </remarks>
		void CollectFrontToBack(std::vector<UIBase*>& a_outUIs) const;

		//-----------------------------------------------------------------------
		// 当たり判定
		//-----------------------------------------------------------------------

		/// <summary>
		/// このフレームにカーソルを受け取る UI を決める
		/// </summary>
		/// <remarks>
		/// 1フレームに1回だけ解く(同じフレームの2回目からは何もしない)。
		/// 解くときに各 UI へ問い合わせる(UIBase::QueryCursor)ので、反応する UI の「内側か」もここで入る。
		/// UISelectable::Update の頭から呼ばれる
		/// </remarks>
		void ResolveCursor(Engine::GameObject::ObjectContext& a_context);

		/// <summary>
		/// このフレームのカーソルを受け取ったか
		/// </summary>
		/// <param name="a_frameIndex">今のフレーム(ObjectContext::frameIndex)</param>
		/// <param name="a_pUI">聞く UI。アドレスの比較にしか使わない</param>
		/// <remarks>このフレームをまだ解いていなければ、誰も受け取っていない</remarks>
		bool IsCursorOwner(uint64_t a_frameIndex, const void* a_pUI) const;

		//-----------------------------------------------------------------------
		// パネル(UIScreen)の積み重ね
		//
		// 開いている(出ている)パネルを、開いた順に持つ。表示の正本は各パネルの Visible で、
		// ここは「どれが上か」だけを持つ(パネルが表示の切り替わりを知らせてくる)
		//-----------------------------------------------------------------------

		// パネルを開く(出して一番上へ積む)
		void Open(UIScreen& a_screen);

		// パネルを閉じる(隠して積み重ねから外す)
		void Close(UIScreen& a_screen);

		/// <summary>
		/// 戻る : 戻るで閉じるパネル(IsCloseOnBack)のうち、一番上のものを閉じる
		/// </summary>
		/// <returns>閉じたら true。閉じるものが無ければ false(進行役が自分の戻るを行う)</returns>
		/// <remarks>モーダルのパネルより下にあるものは閉じない(見えている窓を飛ばして裏を閉じない)</remarks>
		bool Back();

		// 戻るで閉じられるパネルがあるか(Back が何かを閉じるか。操作説明の「戻る」の出し入れ用)
		bool CanBack() const;

		// 一番上に開いているパネル(無ければ nullptr)
		UIScreen* FindTopScreen() const;

		/// <summary>
		/// モーダルのパネルに塞がれているか
		/// </summary>
		/// <param name="a_pObject">調べるオブジェクト(UI でも、そうでなくてもよい)</param>
		/// <remarks>
		/// 一番上のモーダルのパネル、またはそれより上に積まれたパネルの中(子孫か自分)に居なければ塞がれている。
		/// モーダルのパネルが開いていなければ、誰も塞がれていない
		/// </remarks>
		bool IsBlockedByModal(const Engine::GameObject::BaseObject* a_pObject) const;

		/// <summary>
		/// パネルが積み重ねの上から何番目か(エディター用)
		/// </summary>
		/// <returns>一番上が 0。積まれていなければ -1</returns>
		int FindScreenDepth(const Engine::GameObject::ObjectHandle& a_handle) const;

		// パネルが開いた(UIScreen が表示の切り替わりで呼ぶ)。もう積まれていれば一番上へ移す
		void OnScreenOpened(const Engine::GameObject::ObjectHandle& a_handle);

		// パネルが閉じた(UIScreen が表示の切り替わりと解放で呼ぶ)
		void OnScreenClosed(const Engine::GameObject::ObjectHandle& a_handle);

		//-----------------------------------------------------------------------
		// エディター用
		//-----------------------------------------------------------------------

		/// <summary>
		/// 一覧の中身をエディターへ出す(シーン設定パネルの Resources タブから)
		/// </summary>
		/// <remarks>手前から順に、名前・画面での Z順・出ているか・反応するか(遮るか)を並べる。今カーソルを受け取っている UI も出す</remarks>
		void DrawDebug() const;

	private:

		// UI を持っているマネージャー(最初に名乗った UI から受け取る。シーンに1つなので皆同じ)
		Engine::GameObject::ObjectManager* m_pObjectManager = nullptr;

		// 名乗った UI(名乗った順)
		std::vector<Engine::GameObject::ObjectHandle> m_handles = {};

		// 当たり判定を解いたフレーム(まだなら UINT64_MAX)
		uint64_t m_resolvedFrameIndex = UINT64_MAX;

		// このフレームにカーソルを受け取った UI。アドレスの比較にしか使わない(実体は触らない)
		const void* m_pCursorOwner = nullptr;

		// 手前からの並びの作業場所(毎フレーム確保し直さないよう持っておく)
		std::vector<UIBase*> m_frontToBackWork = {};

		// 開いているパネル(後ろほど上)
		std::vector<Engine::GameObject::ObjectHandle> m_screenStack = {};

	private:

		// パネルが実際に出ているか(自分と上の親が全員出ている)
		bool IsScreenShown(const UIScreen* a_pScreen) const;

		// a_pObject が a_rootHandle の子孫か自分か
		bool IsUnder(const Engine::GameObject::BaseObject* a_pObject, const Engine::GameObject::ObjectHandle& a_rootHandle) const;
	};
}

//==========================================================================================
// エディター用 : シーン設定パネルの Resources タブに一覧を出す。
// 毎フレーム作り直す中身なので、保存(Archive)は書かない
//==========================================================================================
template<>
struct Engine::ECS::ResourceTraits<App::Object::UIManager>
{
	static void Edit(Engine::ECS::ResourceEditContext& a_context);
};
