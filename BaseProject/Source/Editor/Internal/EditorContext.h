#pragma once

#include "Editor/EditorCommon.h"

// 選択中のアセット(AssetProperty)の中身を触るので型だけ読む
#include "Engine/Resource/Manager/AssetDatabase/AssetTypes.h"

namespace Engine { struct EngineServices; }

namespace Engine::GameObject
{
	class BaseObject;
}

namespace Editor
{
	class EditorCamera;
	class ScopeTimerProfiler;
	class EffectEditor;
	class PrefabEditor;

	/// <summary>
	/// インスペクターのモード
	/// </summary>
	enum class EInspectorType
	{
		None,
		Entity,
		Asset,
		Game,
	};

	/// <summary>
	/// シーンビューのクリックとギズモが相手にするもの
	/// </summary>
	enum class ESceneViewTarget
	{
		Entity,		// ECS のエンティティ(Entities の一覧を開いているとき)
		GameObject,	// ECS 外のオブジェクト・UI(Objects の一覧を開いているとき)
	};

	/// <summary>
	/// プレハブのコピー&ペースト用クリップボード。
	///
	/// シグネチャだけでなくコンポーネントの初期値バイト列ごと持つので、
	/// 貼り付け先は編集済みの値まで引き継げる。
	/// コンポーネントのタイプIDはワールド生成時に同じ順で振られるため、
	/// 実行中は別シーンのプレハブへ貼っても同じ型を指す。
	/// (アプリを閉じると消える。ファイルには残らない)
	/// </summary>
	struct PrefabClipboard
	{
		bool isValid = false;
		ECS::Signature signature = {};
		std::unordered_map<ECS::ComponentTypeID, std::vector<uint8_t>> dataMap = {};

		/// <summary>クリップボードに載っているコンポーネント数</summary>
		size_t GetCount() const { return signature.count(); }
	};

	/// <summary>
	/// パネル間でやり取りされるメモ帳
	/// </summary>
	struct EditorContext
	{
		float appWindowWidth = 0;
		float appWindowHeight = 0;

		//==============================================================================
		// 現在のインスペクターモード
		//
		// 最後に選んだものの種類になる(SelectAsset / SelectEntity / SelectGameObject が書く)。
		// 一覧のパネルが描かれている間に毎フレーム書き換える形にすると、一覧を並べて開いたとき
		// 最後に描かれたパネルの種類がいつも勝ってしまう
		// (シーンビューでエンティティを選んでも、インスペクターがオブジェクトのままになる)
		//==============================================================================
		EInspectorType eInspectorType = EInspectorType::None;

		//==============================================================================
		// 選択中のアセット
		//
		// 実体はアセットデータベースが持っているものを指しているだけ。
		// ランタイム中にファイルが消えるとその要素ごと消えるので、ポインタだけを
		// 持っていると解放済みメモリを描きにいってしまう。
		// 選択の本体はGUIDにして、ポインタは毎フレーム引き直したものを入れる
		// (引き直すのは PanelManager::ValidateContext。描画より前に一度だけ通る)。
		// 直接書き換えず SelectAsset / ClearAssetSelection を通すこと。
		//==============================================================================
		Resource::AssetProperty* pAssetProp = nullptr;	// 引き直された実体
		Core::GUID selectedAssetGUID = {};			// 選択の本体

		/// <summary>アセットを選択する</summary>
		void SelectAsset(Resource::AssetProperty* a_pAssetProp)
		{
			if (!a_pAssetProp)
			{
				ClearAssetSelection();
				return;
			}

			pAssetProp = a_pAssetProp;
			selectedAssetGUID = a_pAssetProp->guid;
			eInspectorType = EInspectorType::Asset;
		}

		/// <summary>アセットの選択を外す</summary>
		void ClearAssetSelection()
		{
			pAssetProp = nullptr;
			selectedAssetGUID = {};
		}

		//==============================================================================
		// アセットを辿った履歴(戻る用)
		//
		// インスペクターから参照先のアセットへ飛べるようにしたので、
		// 飛ぶ前に見ていたものを積んでおいて戻れるようにする。
		// 実体ポインタではなくGUIDで持つ : アセットデータベースを作り直すと
		// AssetProperty の置き場所ごと変わるため、後から引き直せる形にしておく。
		// 積む・戻るの操作は AssetLink 側(GUIDから実体を引ける場所)にある。
		//==============================================================================
		std::vector<Core::GUID> assetHistoryVec = {};

		// 履歴の上限。これを超えたら古いものから捨てる
		static constexpr size_t ASSET_HISTORY_MAX = 32;

		// 選択中のエンティティ
		std::vector<ECS::Entity> selectedEntities = { ECS::Limits::INVALID_ENTITY };	// 一番先頭が単体選択、インスペクター表示
		bool m_isSelecting = false;													// LCtr押下中は複数選択できる

		//==============================================================================
		// エンティティ選択の操作
		//
		// selectedEntities は
		//   ・空にしない(未選択のときは INVALID_ENTITY を1つだけ持つ)
		//   ・先頭がプライマリ選択＝インスペクターに出るもの
		// を不変条件にしている。直接書き換えず必ずこれらを通すこと。
		//==============================================================================

		/// <summary>インスペクター表示・ギズモ操作の対象になるプライマリ選択</summary>
		ECS::Entity GetPrimaryEntity() const
		{
			if (selectedEntities.empty()) return ECS::Limits::INVALID_ENTITY;
			return selectedEntities.front();
		}

		/// <summary>そのエンティティが選択されているか(ヒエラルキーのハイライト用)</summary>
		bool IsSelectedEntity(const ECS::Entity& a_entity) const
		{
			if (a_entity == ECS::Limits::INVALID_ENTITY) return false;
			return std::find(selectedEntities.begin(), selectedEntities.end(), a_entity) != selectedEntities.end();
		}

		/// <summary>選択解除。空にはせず INVALID を1つだけ残す</summary>
		void ClearEntitySelection()
		{
			selectedEntities.assign(1, ECS::Limits::INVALID_ENTITY);
		}

		/// <summary>
		/// エンティティを選択する
		/// a_isAdditive : true(LCtrl押下中)なら追加選択。すでに選択済みなら選択から外す(トグル)
		///                false なら単体選択で置き換える
		/// </summary>
		void SelectEntity(const ECS::Entity& a_entity, bool a_isAdditive)
		{
			if (a_entity == ECS::Limits::INVALID_ENTITY)
			{
				ClearEntitySelection();
				return;
			}

			eInspectorType = EInspectorType::Entity;

			// 単体選択 : 中身を入れ替えるだけ
			if (!a_isAdditive)
			{
				selectedEntities.assign(1, a_entity);
				return;
			}

			// 追加選択 : すでに入っていればトグルで外す
			auto _it = std::find(selectedEntities.begin(), selectedEntities.end(), a_entity);
			if (_it != selectedEntities.end())
			{
				selectedEntities.erase(_it);
				if (selectedEntities.empty()) ClearEntitySelection();
				return;
			}

			// 未選択状態のダミー(INVALID)が残っていたら取り除いてから追加する
			std::erase(selectedEntities, ECS::Limits::INVALID_ENTITY);
			selectedEntities.push_back(a_entity);
		}

		// 選択中のECS外オブジェクト(ObjectManager管理下)
		// 選ぶときは SelectGameObject を通す(インスペクターの種類も切り替わる)
		GameObject::BaseObject* pGameObject = nullptr;

		/// <summary>ECS外オブジェクトを選択する。エンティティの選択は外す(インスペクターは1つしか出せないため)</summary>
		void SelectGameObject(GameObject::BaseObject* a_pObject)
		{
			pGameObject = a_pObject;
			if (!a_pObject) return;

			ClearEntitySelection();
			eInspectorType = EInspectorType::Game;
		}

		//==============================================================================
		// シーンビューのクリックとギズモの相手
		//
		// どちらの一覧(Entities / Objects)を開いているかで決める。
		// UI はエンティティの描画メッシュと画面で重なるので、両方を同時に受け付けると
		// UI を押したつもりでもエンティティに吸われ、UI のハンドルも掴めなくなるため。
		//
		//   ・片方の一覧だけが描かれている(同じ場所のタブで、片方が前に出ている) … そちら
		//   ・両方とも描かれている(別々の場所に置いている)                       … 最後に触ったほう
		//   ・どちらも描かれていない                                              … 前のまま
		//
		// 一覧は毎フレーム ReportHierarchyShown で知らせ、シーンビューが描く前に
		// ResolveSceneViewTarget で決める(一覧はシーンビューより先に描かれる)
		//==============================================================================
		ESceneViewTarget eSceneViewTarget = ESceneViewTarget::Entity;
		bool isEntityHierarchyShown = false;	// このフレームに Entities の一覧が描かれたか
		bool isObjectHierarchyShown = false;	// このフレームに Objects の一覧が描かれたか

		/// <summary>フレームの頭で、描かれたかどうかを下ろす(PanelManager が呼ぶ)</summary>
		void BeginHierarchyReport()
		{
			isEntityHierarchyShown = false;
			isObjectHierarchyShown = false;
		}

		/// <summary>一覧が描かれたことを知らせる。触っている(フォーカスがある)ならその場で相手を切り替える</summary>
		void ReportHierarchyShown(ESceneViewTarget a_target, bool a_isFocused)
		{
			if (a_target == ESceneViewTarget::Entity) isEntityHierarchyShown = true;
			else isObjectHierarchyShown = true;

			if (a_isFocused) eSceneViewTarget = a_target;
		}

		/// <summary>片方だけが描かれていればそちらにする</summary>
		void ResolveSceneViewTarget()
		{
			if (isEntityHierarchyShown == isObjectHierarchyShown) return;
			eSceneViewTarget = isEntityHierarchyShown ? ESceneViewTarget::Entity : ESceneViewTarget::GameObject;
		}

		// プレハブのシグネチャ+初期値のコピー先
		PrefabClipboard prefabClipboard = {};

		// エディターカメラポインタ
		EditorCamera* pEditorCamera = nullptr;

		// エフェクトエディター(モーダルの確認画面)。アセットの「Open Effect Editor」から開く
		EffectEditor* pEffectEditor = nullptr;

		// プレハブエディター(モーダルの編集画面)。アセットの「Open Prefab Editor」から開く
		PrefabEditor* pPrefabEditor = nullptr;

		// アプリ寿命のサービス一式(借り物) : 正本は MainEngine が持っている。
		// アセットデータベースやリソースマネージャーはここから引くこと
		Engine::EngineServices* pServices = nullptr;

		// プロファイラポインタ : 計測はプロファイラ側が行い、パネルは結果を読むだけ
		ScopeTimerProfiler* pProfiler = nullptr;

		//==============================================================================
		// シーンに紐づくものを捨てる
		//
		// 選択中のエンティティとゲームオブジェクトは、そのシーンのワールド・
		// オブジェクトマネージャーが持っているものを指している。
		// シーンが切り替わると実体ごと消えるため、持ち越すと解放済みメモリを触る。
		// アセット選択(pAssetProp)はアセットデータベースの持ち物でシーンを跨いで
		// 生きているので、ここでは捨てない。
		//==============================================================================
		void ClearSceneContext()
		{
			ClearEntitySelection();
			pGameObject = nullptr;

			// アセットを見ていたならその表示は残す
			if (eInspectorType == EInspectorType::Entity || eInspectorType == EInspectorType::Game)
			{
				eInspectorType = EInspectorType::None;
			}
		}
	};
}