#pragma once

#include "Engine/GameObject/ObjectHierarchy/ObjectHierarchy.h"	// ObjectHandle
#include "Engine/ECS/World/ResourceStore/ResourceTraits.h"

namespace Engine::GameObject
{
	class ObjectManager;
}

namespace App::Object
{
	class UIBase;

	//======================================================================================
	// 画面全体の UI を見る係(ワールドリソース。ワールド = シーンごとに1つ)
	//
	// 置いてある UI(UIBase の系統)は Awake で名乗り、Release で外れる。
	// ここが持つのはハンドルだけで、実体はいつも ObjectManager から引き直す
	// (消えた UI を指していても、引けなければ飛ばすだけで済む)。
	//
	// ワールドごとに置くので、重ねたシーン(ポーズ・設定画面)の UI とは混ざらない。
	//
	// 今持っているのは一覧だけ。当たり判定・Z順(UI 整理の Step 3)と、
	// パネルの開け閉め(Step 4)はこの後ここへ移す。計画は 資料/環境/UI_REFACTORING_PLAN.md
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
		/// 並びは画面での Z順(CalcWorldAnchor の layer)の大きい順。同じ値なら一覧に後から載ったほうが手前。
		/// 同じ値のときに描画と同じ順にそろえるのは Step 3 で行う
		/// </remarks>
		void CollectFrontToBack(std::vector<UIBase*>& a_outUIs) const;

		/// <summary>
		/// 一覧の中身をエディターへ出す(シーン設定パネルの Resources タブから)
		/// </summary>
		/// <remarks>手前から順に、名前・画面での Z順・出ているか・押せるかを並べる</remarks>
		void DrawDebug() const;

	private:

		// UI を持っているマネージャー(最初に名乗った UI から受け取る。シーンに1つなので皆同じ)
		Engine::GameObject::ObjectManager* m_pObjectManager = nullptr;

		// 名乗った UI(名乗った順)
		std::vector<Engine::GameObject::ObjectHandle> m_handles = {};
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
