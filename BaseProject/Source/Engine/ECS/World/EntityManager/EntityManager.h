#pragma once

#include "EntityTable.h"
#include "Engine/ECS/World/EntityManager/ArchetypeStorage/ArchetypeStorage.h"

namespace Engine { struct EngineServices; }

namespace Engine::ECS
{
	// コンポーネントごとの初期値(バイト列)
	using ComponentDataMap = std::unordered_map<ComponentTypeID, std::vector<uint8_t>>;

	class ComponentMetaRegistry;

	//==========================================================================================
	// エンティティの置き場
	//
	// エンティティID(EntityTable)とチャンク上の実体(ArchetypeStorage)を
	// 食い違わないように一緒に動かす。生成・削除・引っ越しの実処理はすべてここ。
	//
	// 「いつ動かすか」(予約と反映の順番)や「初期化をやり直すか」といった
	// 決めごとは World が持ち、ここは言われたとおりに動かすだけ。
	// 反復(ForEach / システム)の最中に構造を変える関数を呼んではいけない。
	//==========================================================================================
	class EntityManager
	{
	public:

		// 初期化 : 型情報と、解放フックに渡すサービスを受け取る
		void Init(ComponentMetaRegistry* a_pRegistry, const EngineServices* a_pServices);

		//------------------------------------------------------------------------------------------
		// 構造の変更
		//------------------------------------------------------------------------------------------

		/// <summary>
		/// エンティティを作り、全コンポーネントを既定値で構築する
		/// </summary>
		/// <returns>作れなければ INVALID_ENTITY</returns>
		Entity Create(const Signature& a_sig);

		/// <summary>
		/// エンティティを消す : 借りているものを返してからチャンクと ID を解放する
		/// </summary>
		void Destroy(const Entity& a_entity);

		/// <summary>
		/// エンティティを別のアーキタイプへ引っ越す
		/// </summary>
		/// <param name="a_toSig">引っ越し先のシグネチャ</param>
		/// <param name="a_initData">引っ越し先で上書きする初期値</param>
		/// <param name="a_isReleaseAll">持っているもの全部を返させるか(初期化をやり直すとき)</param>
		void Move(const Entity& a_entity, const Signature& a_toSig, const ComponentDataMap& a_initData, bool a_isReleaseAll);

		/// <summary>
		/// 初期値のバイト列をコンポーネントへ書き込む(持っていないものは飛ばす)
		/// </summary>
		void WriteComponentData(const Entity& a_entity, const ComponentDataMap& a_dataMap);

		//------------------------------------------------------------------------------------------
		// 参照
		//------------------------------------------------------------------------------------------

		bool IsAlive(const Entity& a_entity) { return m_entityTable.IsAlive(a_entity); }
		const Signature& GetSignature(const Entity& a_entity) const { return m_entityTable.GetSignature(a_entity); }
		const EntityLocation& GetLocation(const Entity& a_entity) const { return m_entityTable.GetLocation(a_entity); }
		const std::vector<EntityLocation>& GetAllEntityLocation() const { return m_entityTable.GetAllEntityLocation(); }
		UINT GetAliveEntityCount() const { return m_entityTable.GetAliveEntityCount(); }

		// コンポーネント単体 : 持っていなければ nullptr
		uint8_t* RefComponent(const Entity& a_entity, ComponentTypeID a_typeID);

		uint8_t* RefComponent(const EntityLocation& a_entityLocation, ComponentTypeID a_typeID);

		// チャンク内のコンポーネント配列の先頭 : 持っていなければ nullptr
		uint8_t* RefComponentArray(Chunk* a_pChunk, ComponentTypeID a_typeID) { return m_archetypeStorage.RefComponentArray(a_pChunk, a_typeID); }

		// アーキタイプ(生成順) : 反復(ForEach)とクエリのキャッシュが直接たどる
		const std::vector<std::unique_ptr<Archetype>>& GetArchetypeVec() const { return m_archetypeStorage.GetArchetypeVec(); }
		uint32_t GetArchetypeCount() const { return m_archetypeStorage.GetArchetypeCount(); }

		// クエリのキャッシュ用 : 増えたアーキタイプだけ照合する / チャンクを並べ直す
		void MatchNewArchetypes(const Signature& a_sig, const Signature& a_excludeSig, uint32_t a_fromIndex, std::vector<Archetype*>& a_inoutArchetypeVec) const
		{
			m_archetypeStorage.MatchNewArchetypes(a_sig, a_excludeSig, a_fromIndex, a_inoutArchetypeVec);
		}
		static void GatherChunks(const std::vector<Archetype*>& a_archetypeVec, std::vector<Chunk*>& a_outChunkVec)
		{
			ArchetypeStorage::GatherChunks(a_archetypeVec, a_outChunkVec);
		}

		// アーキタイプの世代 : チャンクが増減するたびに進む
		uint64_t GetArchetypeGeneration() const { return m_archetypeStorage.GetGeneration(); }

		// 中身の参照のみ(プロファイラ用)
		const EntityTable& GetEntityTable() const { return m_entityTable; }
		const ArchetypeStorage& GetArchetypeStorage() const { return m_archetypeStorage; }

	private:

		// チャンクへ載せて、住所とシグネチャを記録する
		void AttachToChunk(const Entity& a_entity, const Signature& a_sig);

		// チャンクから抜く。末尾を穴へ詰めたときは、動いたエンティティの住所を直す
		void DetachFromChunk(const EntityLocation& a_location);

		/// <summary>
		/// シグネチャを変更するにあたって、返却する必要があるリソースをコンポーネントが持っていた場合ワールド側に返却する処理を入れる
		/// </summary>
		void ReleaseBeforeMove(const EntityLocation& a_location, const Signature& a_oldSig, const Signature& a_toSig, const ComponentDataMap& a_initData, bool a_isReleaseAll);

		// コンポーネントが借りているものを返させる
		void ReleaseComponents(const Entity& a_entity, const Signature& a_sig);
		void ReleaseComponentData(ComponentTypeID a_compID, uint8_t* a_pData);

	private:

		EntityTable		m_entityTable;
		ArchetypeStorage	m_archetypeStorage;

		ComponentMetaRegistry*	m_pRegistry = nullptr;
		const EngineServices*	m_pServices = nullptr;	// 解放フックに渡す
	};
}
