#include "ResourceManager.h"
#include "Engine/Scene/SceneManager/SceneManager.h"

namespace Engine::Resource
{
	void ResourceManager::Release()
	{
		SweepUnusedAll();

		//----------------------------------------------------------------------------------
		// 全プール解放 : 型の一覧(ManagedResourceTypes)の順に、持ち主から先に捨てる。
		// ここで解放し損ねたリソースは MainEngine が壊れるまで生き残ってしまい、
		// それより先に解放される他マネージャー(AudioEngine など)を掴んだまま落ちる。
		// 一覧から作るので、型を足してもここは直さなくてよい
		//----------------------------------------------------------------------------------
		ForEachResourceType([this](auto a_tag)
			{
				using T = typename decltype(a_tag)::type;
				ReleaseData<T>();
			});
	}

	//======================================================================================
	// 遅いフレームの記録に出す読み込みの名前
	//======================================================================================
	std::string ResourceManager::MakeHitchLoadLabel(const Core::GUID& a_guid) const
	{
		std::string _label(static_cast<size_t>(std::max(BuildDepth(), 0)) * 2, ' ');

		const std::string _path = m_upAssetDatabase ? m_upAssetDatabase->GetFilePathFromGUID(a_guid) : std::string();
		_label += _path.empty() ? a_guid.String() : _path;
		return _label;
	}

	//======================================================================================
	// 使われなくなったリソースを片付ける
	//--------------------------------------------------------------------------------------
	// 生きている読み込みの場(LoadScope.h)からたどれないものだけを破棄する。
	// 持ち主はハンドルを返さないので、数えるのは「どの場が読んだか」と「組み立てのときの依存」だけ。
	//
	// 呼ぶのはシーンの切れ目(SceneManager::PopScene でシーンが1つも残らなくなったとき)。
	// 場が終わった瞬間に捨てないのは、重ねたシーンを外すたびに読み直しが走るのを避けるため
	// (実質シーン内のキャッシュとして残す)。
	//======================================================================================
	void ResourceManager::SweepUnusedAll()
	{
		//----------------------------------------------------------------------------------
		// 型の一覧の順に、持ち主から先に片付ける。
		// 先に中身を消すと、参照が残っているのに実体が無い状態を挟んでしまう。
		// また持ち主が消えた後でないと、持たれている側の参照は 0 にならない。
		//
		// 片付けない種別は種別の表(isSweepable)で決まる。
		// シェーダーは使い回すので片付けない(パスの構築時に引くだけで、持ち主が居ない時間帯がある)
		//----------------------------------------------------------------------------------
		SweepContext _context = {};
		CollectAliveKeys(_context);
		ForEachResourceType([this, &_context](auto a_tag)
			{
				using T = typename decltype(a_tag)::type;
				if constexpr (GetAssetTypeInfo(AssetTraits<T>::TYPE).isSweepable)
				{
					SweepUnusedInContext<T>(_context);
				}
			});

		ENGINE_LOG("[Resource] 片付け : %zu 件を捨て、%zu 件を残しました", _context.freedCount, _context.aliveKeySet.size());
	}

	//======================================================================================
	// 生きているものの印付け
	//--------------------------------------------------------------------------------------
	// 起点 : 生きている場に属すもの・読込中のもの・片付けない種別(シェーダーなど)。
	// そこから組み立てのときに記録した依存をたどり、届いたものも生きているとみなす。
	// (後から別の場が同じモデルを読んでも、場が足されるのはモデルだけなので、
	//  中身のメッシュやテクスチャはここでたどらないと捨てられてしまう)
	//======================================================================================
	void ResourceManager::CollectAliveKeys(SweepContext& a_context)
	{
		const LoadScopeMask _liveMask = m_liveScopeMask.load(std::memory_order_acquire);

		std::vector<ResourceKey> _stack = {};
		std::unordered_map<uint64_t, std::vector<ResourceKey>> _dependencyMap = {};

		// 起点を集め、ついでに依存を写しておく(たどる間にスロットのロックを取り直さないため)
		ForEachResourceType([this, _liveMask, &_stack, &_dependencyMap](auto a_tag)
			{
				using T = typename decltype(a_tag)::type;
				auto& _data = RefData<T>();
				const size_t _poolSize = _data.pool.Size();
				if (_poolSize == 0) return;
				EnsureSlot<T>(static_cast<uint16_t>(_poolSize - 1));

				constexpr bool IS_SWEEPABLE = GetAssetTypeInfo(AssetTraits<T>::TYPE).isSweepable;
				for (size_t _i = 0; _i < _poolSize; ++_i)
				{
					const uint16_t _index = static_cast<uint16_t>(_i);
					if (!_data.pool.IsOccupied(_index)) continue;

					auto* _pSlot = RefSlot<T>(_index);
					if (!_pSlot) continue;

					const ResourceKey _key{ AssetTraits<T>::TYPE, _index, _data.pool.GetGeneration(_index) };
					{
						std::lock_guard _lock(_pSlot->dependencyMutex);
						if (!_pSlot->dependencies.empty()) _dependencyMap[_key.Pack()] = _pSlot->dependencies;
					}

					const bool _isLoading = _pSlot->state.load(std::memory_order_acquire) == EResourceState::Loading;
					const bool _isInLiveScope = (_pSlot->scopeMask.load(std::memory_order_acquire) & _liveMask) != 0;
					if (!IS_SWEEPABLE || _isLoading || _isInLiveScope) _stack.push_back(_key);
				}
			});

		// 依存をたどる
		while (!_stack.empty())
		{
			const ResourceKey _key = _stack.back();
			_stack.pop_back();
			if (!a_context.aliveKeySet.insert(_key.Pack()).second) continue;

			auto _it = _dependencyMap.find(_key.Pack());
			if (_it == _dependencyMap.end()) continue;
			for (const ResourceKey& _child : _it->second) _stack.push_back(_child);
		}
	}

	//======================================================================================
	// 読み込みの場
	//======================================================================================
	LoadScopeID ResourceManager::CreateLoadScope(const std::string& a_name)
	{
		const LoadScopeMask _liveMask = m_liveScopeMask.load(std::memory_order_acquire);

		// 空いている番号を探す : 直前に外したものはなるべく使わない(古い記録が残っている間に混ざらないよう)
		for (size_t _n = 0; _n < MAX_LOAD_SCOPE_COUNT - 1; ++_n)
		{
			const LoadScopeID _id = static_cast<LoadScopeID>(1 + (m_nextScopeID - 1 + _n) % (MAX_LOAD_SCOPE_COUNT - 1));
			const LoadScopeMask _bit = ToLoadScopeMask(_id);
			if ((_liveMask & _bit) != 0) continue;

			//------------------------------------------------------------------------------
			// 前にこの番号を使っていた場の記録を消す
			//
			// 外した場の記録は片付けまで残っている。消さずに使い回すと、
			// 前の場だけが読んだものまで新しい場の持ち物に見えてしまう
			//------------------------------------------------------------------------------
			ForEachResourceType([this, _bit](auto a_tag)
				{
					using T = typename decltype(a_tag)::type;
					auto& _data = RefData<T>();
					std::shared_lock _lock(_data.slotMutex);
					for (auto& _upSlot : _data.slots)
					{
						_upSlot->scopeMask.fetch_and(~_bit, std::memory_order_acq_rel);
					}
				});

			m_scopeNameArray[_id] = a_name;
			m_liveScopeMask.fetch_or(_bit, std::memory_order_acq_rel);
			m_nextScopeID = static_cast<LoadScopeID>(1 + _id % (MAX_LOAD_SCOPE_COUNT - 1));
			return _id;
		}

		ENGINE_WARNING("[Resource] 読み込みの場が足りません(%zu 個)。エンジンの場として扱います : %s",
			MAX_LOAD_SCOPE_COUNT - 1, a_name.c_str());
		return PERSISTENT_LOAD_SCOPE;
	}

	void ResourceManager::ReleaseLoadScope(LoadScopeID a_id)
	{
		if (a_id == PERSISTENT_LOAD_SCOPE || a_id >= MAX_LOAD_SCOPE_COUNT) return;

		m_liveScopeMask.fetch_and(~ToLoadScopeMask(a_id), std::memory_order_acq_rel);
		m_scopeNameArray[a_id].clear();
	}

	//======================================================================================
	// アセットの種別から型を引く
	//--------------------------------------------------------------------------------------
	// 型の一覧(ManagedResourceTypes)を回し、AssetTraits<T>::TYPE が一致した型で呼ぶ。
	// 一覧と AssetTraits から作るので、型を足してもここは直さなくてよい。
	//
	// a_func には std::type_identity<T> を渡すので、受け側は
	//   using T = typename decltype(a_tag)::type;
	// で型を取り出す
	//======================================================================================
	template<typename Func>
	bool ResourceManager::VisitAssetType(const Core::GUID& a_guid, Func&& a_func)
	{
		// 種別は写しで受け取る(実体はデータベースの持ち物で、Update で書き換わりうる)
		const EAssetType _type = m_upAssetDatabase->GetTypeFromGUID(a_guid);
		if (_type == EAssetType::Unknown) return false;

		bool _isFound = false;
		ForEachResourceType([&](auto a_tag)
			{
				using T = typename decltype(a_tag)::type;
				if (_isFound || AssetTraits<T>::TYPE != _type) return;

				_isFound = true;
				a_func(a_tag);
			});

		// 見つからなければ、シーンなどこのマネージャーが持たない種別
		return _isFound;
	}

	//======================================================================================
	// 型を知らないままの読み込み要求
	//--------------------------------------------------------------------------------------
	// ジョブへ流すのは、ほかの場所でも非同期に読まれている種別だけにしてある(種別の表の isAsyncLoad)。
	// それ以外は今まで呼び出しスレッドでしか読まれてこなかったので、
	// ワーカーから読んで大丈夫かを確かめていない。
	// プレハブはワールドを引きながら読むので、必ず呼び出し元のシーンのワールドを掴ませる
	//======================================================================================
	bool ResourceManager::RequestLoadByGUID(const Core::GUID& a_guid)
	{
		return VisitAssetType(a_guid, [this, &a_guid](auto a_tag)
			{
				using T = typename decltype(a_tag)::type;

				// ジョブへ流してよい種別は種別の表(isAsyncLoad)で決まる
				constexpr bool IS_ASYNC = GetAssetTypeInfo(AssetTraits<T>::TYPE).isAsyncLoad;

				if constexpr (IS_ASYNC)
				{
					RequestLoad<T>(a_guid);		// ジョブへ流す : 待たない
				}
				else
				{
					LoadImmediate<T>(a_guid);	// その場で読み切る
				}
			});
	}

	//======================================================================================
	// 型を知らないままの状態の取得
	//======================================================================================
	EResourceState ResourceManager::GetStateByGUID(const Core::GUID& a_guid)
	{
		// 読めない種別・消えたアセットは「もう届かない」ものとして扱う
		EResourceState _state = EResourceState::Failed;
		VisitAssetType(a_guid, [this, &a_guid, &_state](auto a_tag)
			{
				using T = typename decltype(a_tag)::type;
				_state = GetState<T>(a_guid);
			});
		return _state;
	}

	//======================================================================================
	// 読み込み要求の記録
	//======================================================================================
	void ResourceManager::BeginRecordRequests()
	{
		std::lock_guard _lock(m_recordMutex);

		if (m_isRecordingRequests.load(std::memory_order_acquire))
		{
			ENGINE_WARNING("[Resource] 読み込み要求の記録が二重に始められました。前の記録は捨てます");
		}

		m_recordedGUIDVec.clear();
		m_recordedGUIDSet.clear();
		m_isRecordingRequests.store(true, std::memory_order_release);
	}

	std::vector<Core::GUID> ResourceManager::EndRecordRequests()
	{
		std::lock_guard _lock(m_recordMutex);

		m_isRecordingRequests.store(false, std::memory_order_release);

		std::vector<Core::GUID> _result = std::move(m_recordedGUIDVec);
		m_recordedGUIDVec.clear();
		m_recordedGUIDSet.clear();
		return _result;
	}

	void ResourceManager::RecordRequest(const Core::GUID& a_guid)
	{
		std::lock_guard _lock(m_recordMutex);

		// 記録中かを見てからロックを取るまでの間に止められていたら数えない
		if (!m_isRecordingRequests.load(std::memory_order_acquire)) return;

		if (m_recordedGUIDSet.insert(a_guid).second)
		{
			m_recordedGUIDVec.push_back(a_guid);
		}
	}

	void ResourceManager::ReportAssetUsage(const Core::GUID& a_guid)
	{
		if (auto* _pSceneManager = m_pSceneManager.load(std::memory_order_acquire))
		{
			_pSceneManager->RecordUsedAsset(a_guid);
		}
	}

	ResourceManager::ResourceManager()
		: m_upAssetDatabase(std::make_unique<AssetDatabase>())
	{}
	ResourceManager::~ResourceManager() = default;
}