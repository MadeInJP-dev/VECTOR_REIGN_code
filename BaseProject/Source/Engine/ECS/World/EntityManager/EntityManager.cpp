#include "EntityManager.h"

#include "Engine/ECS/World/EntityManager/ArchetypeStorage/Chunk.h"
#include "Engine/ECS/ComponentRegistry/ComponentMetaRegistry.h"

namespace Engine::ECS
{
	void EntityManager::Init(ComponentMetaRegistry* a_pRegistry, const EngineServices* a_pServices)
	{
		m_pRegistry = a_pRegistry;
		m_pServices = a_pServices;

		m_entityTable.Init();
		m_archetypeStorage.Init(a_pRegistry);
	}

	//======================================================================================
	// 生成
	//======================================================================================
	Entity EntityManager::Create(const Signature& a_sig)
	{
		const Entity _entity = m_entityTable.CreateEntity(a_sig);
		if (_entity == Limits::INVALID_ENTITY) return Limits::INVALID_ENTITY;

		AttachToChunk(_entity, a_sig);

		// シグネチャごとにコンストラクタを回す
		for (ComponentTypeID _compID = 0; _compID < a_sig.size(); ++_compID)
		{
			if (!a_sig.test(_compID)) continue;
			m_pRegistry->GetFunc(_compID).construct(RefComponent(_entity, _compID));
		}

		return _entity;
	}

	//======================================================================================
	// 削除
	//======================================================================================
	void EntityManager::Destroy(const Entity& a_entity)
	{
		// 住所は値で持つ。DestroyEntity で元の住所は空に戻される
		const EntityLocation _loca = m_entityTable.GetLocation(a_entity);
		if (!_loca.pChunk) return;

		// 消える前に、コンポーネントが借りているものを返させる。
		// コンポーネントはデストラクタが走らない(trivially copyable 縛り)ので、
		// 音のインスタンスやライトのように返す必要があるものはここで返す
		// (リソースは読み込みの場が寿命を決めるので返さなくてよい)
		ReleaseComponents(a_entity, m_entityTable.GetSignature(a_entity));

		DetachFromChunk(_loca);
		m_entityTable.DestroyEntity(a_entity);
	}

	//======================================================================================
	// 引っ越し
	//--------------------------------------------------------------------------------------
	// 返却 → 新チャンクへ載せる → コピー → 旧チャンクから抜く → 初期値で上書き
	//
	// 旧チャンクから抜くのを最後にしているので、コピーの間は元のデータが動かない。
	// 一時バッファが要らず、引っ越しでヒープを確保しない
	//======================================================================================
	void EntityManager::Move(const Entity& a_entity, const Signature& a_toSig, const ComponentDataMap& a_initData, bool a_isReleaseAll)
	{
		// 引っ越しするエンティティのシグネチャと住所を取得
		const Signature _oldSig = m_entityTable.GetSignature(a_entity);
		const EntityLocation _oldLoca = m_entityTable.GetLocation(a_entity);

		// 借りているものを返させる
		ReleaseBeforeMove(_oldLoca, _oldSig, a_toSig, a_initData, a_isReleaseAll);

		// 同じ構成なら動かない
		if (_oldSig == a_toSig)
		{
			WriteComponentData(a_entity,a_initData);
			return;
		}

		// 先に新しい場所を作る
		AttachToChunk(a_entity,a_toSig);

		// 作った場所に対してデータを入れていく
		for (ComponentTypeID _compID = 0; _compID < a_toSig.size(); ++_compID)
		{
			if (!a_toSig.test(_compID)) continue;
			uint8_t* _pDst = RefComponent(a_entity,_compID);

			// 引っ越し前からあるデータはコピー
			if (_oldSig.test(_compID))
			{
				const uint8_t* _pSrc = m_archetypeStorage.RefComponent(_oldLoca, _compID);
				std::memcpy(_pDst, _pSrc, m_pRegistry->GetMetaData(_compID).compSize);
			}
			// 新規に出来たコンポーネントはコンストラクタで初期化
			else
			{
				m_pRegistry->GetFunc(_compID).construct(_pDst);
			}
		}

		// 最後に元の場所から抜く : 末尾と入れ替わったエンティティの住所はここで変更される
		DetachFromChunk(_oldLoca);

		// エンティティを初期値で上書き
		WriteComponentData(a_entity, a_initData);
	}

	void EntityManager::WriteComponentData(const Entity& a_entity, const ComponentDataMap& a_dataMap)
	{
		const Signature& _sig = m_entityTable.GetSignature(a_entity);

		for (const auto& [_compID, _buffer] : a_dataMap)
		{
			// 書く場所が無いもの・中身が無いものは飛ばす
			if (!_sig.test(_compID)) continue;
			if (_buffer.empty()) continue;

			uint8_t* _pData = RefComponent(a_entity, _compID);
			if (!_pData) continue;

			// バッファが短いときに読み越さない
			const size_t _size = m_pRegistry->GetMetaData(_compID).compSize;
			const size_t _copy = (_size < _buffer.size()) ? _size : _buffer.size();
			std::memcpy(_pData, _buffer.data(), _copy);
		}
	}

	uint8_t* EntityManager::RefComponent(const Entity& a_entity, ComponentTypeID a_typeID)
	{
		return m_archetypeStorage.RefComponent(m_entityTable.GetLocation(a_entity), a_typeID);
	}

	uint8_t* EntityManager::RefComponent(const EntityLocation& a_entityLocation, ComponentTypeID a_typeID)
	{
		return m_archetypeStorage.RefComponent(a_entityLocation, a_typeID);
	}

	//======================================================================================
	// 内部処理
	//======================================================================================
	void EntityManager::AttachToChunk(const Entity& a_entity, const Signature& a_sig)
	{
		const EntityLocation _loca = m_archetypeStorage.AllocationEntity(a_entity, a_sig);
		m_entityTable.SetEntityLocation(a_entity, _loca);
		m_entityTable.SetSignature(a_entity, a_sig);
	}

	void EntityManager::DetachFromChunk(const EntityLocation& a_location)
	{
		// アーキタイプから抜いて、穴へ詰めたエンティティの情報をもらう
		auto [_movedEntity, _movedIdx] = m_archetypeStorage.RemoveEntity(a_location);

		// 末尾を抜いたときは誰も動いていない
		if (_movedEntity != Limits::INVALID_ENTITY)
		{
			m_entityTable.RefEntityLocation(_movedEntity).chunkIndex = _movedIdx;
		}
	}

	//--------------------------------------------------------------------------------------
	// 借りているものを返させる
	//
	// 対象は次の3つ。どれも引っ越しのコピーより前に実体へ呼ぶので、
	// ハンドルを空にした結果は引っ越し先へそのまま伝わる。
	//
	//   ・外されるコンポーネント       : この先持ち主がいなくなる
	//   ・初期値で上書きされるもの     : 今持っているぶんが宙に浮く
	//   ・初期化をやり直すエンティティ : 直後に取り直されるので、返さないと二重に持つ
	//--------------------------------------------------------------------------------------
	void EntityManager::ReleaseBeforeMove(const EntityLocation& a_location, const Signature& a_oldSig, const Signature& a_toSig, const ComponentDataMap& a_initData, bool a_isReleaseAll)
	{
		// 変更前のシグネチャからコンポーネントIDを取得
		for (ComponentTypeID _compID = 0; _compID < a_oldSig.size(); ++_compID)
		{
			// シグネチャに含まれているかチェック
			if (!a_oldSig.test(_compID)) continue;

			// コンポーネントの操作を決める
			const bool _isRemoved = !a_toSig.test(_compID);					// 削除するかどうか
			const bool _isOverwritten = a_initData.contains(_compID);		// 上書きするかどうか

			// 引っ越し先へそのまま持っていくものは返さない
			if (!_isRemoved && !_isOverwritten && !a_isReleaseAll) continue;

			// コンポーネントが覚えている解放処理を通す
			ReleaseComponentData(_compID, RefComponent(a_location, _compID));
		}
	}

	//--------------------------------------------------------------------------------------
	// ComponentTraits<T>::Release を書いてあるコンポーネントだけが対象。
	// 解放フックはハンドルを空にするので、返したものを持ち主のふりで持ち続けない。
	//--------------------------------------------------------------------------------------
	void EntityManager::ReleaseComponents(const Entity& a_entity, const Signature& a_sig)
	{
		for (ComponentTypeID _compID = 0; _compID < a_sig.size(); ++_compID)
		{
			if (!a_sig.test(_compID)) continue;
			ReleaseComponentData(_compID, RefComponent(a_entity, _compID));
		}
	}

	void EntityManager::ReleaseComponentData(ComponentTypeID a_compID, uint8_t* a_pData)
	{
		if (!a_pData) return;

		const auto& _release = m_pRegistry->GetFunc(a_compID).release;
		if (!_release) return;

		_release(a_pData, *m_pServices);
	}
}
