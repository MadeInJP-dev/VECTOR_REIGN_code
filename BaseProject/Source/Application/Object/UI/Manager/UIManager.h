#pragma once

#include "Engine/GameObject/ObjectHierarchy/ObjectHierarchy.h"	// ObjectHandle
#include "Engine/ECS/World/ResourceStore/ResourceTraits.h"

namespace Engine::GameObject
{
	class ObjectManager;
	struct ObjectContext;
}

namespace App::Object
{
	class UIBase;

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
	// ワールドごとに置くので、重ねたシーン(ポーズ・設定画面)の UI とは混ざらない。
	// パネルの開け閉め(UI 整理の Step 4)はこの後ここへ移す。計画は 資料/環境/UI_REFACTORING_PLAN.md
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
		/// 並びは描画と同じ : 画面での Z順(CalcWorldAnchor の layer)の大きい順、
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
