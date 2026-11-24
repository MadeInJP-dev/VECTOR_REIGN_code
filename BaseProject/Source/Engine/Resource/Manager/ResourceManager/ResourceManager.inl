#pragma once

//==========================================================================================
// ResourceManager のテンプレートの実装(ResourceManager.h の末尾から読む)
//==========================================================================================
namespace Engine::Resource
{
	// リソースの読み込み要求 : 待たない
	template<typename T>
	inline Handle<T> ResourceManager::RequestLoad(const Core::GUID& a_guid)
	{
		bool _isOwner = false;
		const Handle<T> _handle = RequestSlot<T>(a_guid, _isOwner);

		// 既に読込中 / 読込済み : 何もしない
		if (!_isOwner) return _handle;

		auto* _pJobSystem = m_pJobSystem.load(std::memory_order_acquire);
		if (_pJobSystem == nullptr)
		{
			// ジョブシステムが未登録(起動直後・ツール実行など)ならその場で読む
			if (TryClaimBuild<T>(_handle)) BuildIntoSlot<T>(a_guid, _handle, nullptr);
			return _handle;
		}

		// 組み立て中は Loading なので、片付けに引き抜かれることはない。
		// 読み終わるまで数えておく : 積めなかったときは下で戻す
		m_inFlightLoadCount.fetch_add(1, std::memory_order_acq_rel);

		// ジョブが走るまでに LoadImmediate で待つ側が先に担当を取っていたら、
		// そちらが組み立てる(または組み立て終えている)ので何もしない
		Thread::Job* _pJob = _pJobSystem->PushJob(
			[this, a_guid, _handle]()
			{
				if (TryClaimBuild<T>(_handle)) BuildIntoSlot<T>(a_guid, _handle, nullptr);
				m_inFlightLoadCount.fetch_sub(1, std::memory_order_acq_rel);
			}
		);

		// 積めなかった(ジョブシステムが止まっている) : その場で読む。
		// 放っておくと Loading のまま誰も読まず、待つ側が永久に起きてこない
		if (_pJob == nullptr)
		{
			if (TryClaimBuild<T>(_handle)) BuildIntoSlot<T>(a_guid, _handle, nullptr);
			m_inFlightLoadCount.fetch_sub(1, std::memory_order_acq_rel);
		}

		return _handle;
	}

	template<typename T>
	inline void ResourceManager::RequestLoad(Handle<T>& a_outHandle, const Core::GUID& a_guid)
	{
		a_outHandle = a_guid.IsValid() ? RequestLoad<T>(a_guid) : Handle<T>();
		if (!IsValid(a_outHandle)) a_outHandle = {};
	}

	// リソースのロード : 実体ができるまで待つ
	template<typename T>
	inline Handle<T> ResourceManager::LoadImmediate(const Core::GUID& a_guid, const ResourceBuildContext* a_pBuildContext)
	{
		bool _isOwner = false;
		const Handle<T> _handle = RequestSlot<T>(a_guid, _isOwner);

		// 担当を取れたら自分で組み立てる。新しく押さえたときに加え、
		// RequestLoad が積んだジョブがまだ走っていないときもここで取れる。
		// 走っていないジョブを待って寝ると、ワーカーが全員待ちでふさがったときに誰も回さず止まる
		if (TryClaimBuild<T>(_handle))
		{
			// 自分がビルド担当 : 呼び出しスレッドで読み切る。
			// メインスレッドなら読み終わるまでフレームが止まるので、遅いフレームの記録に出す
			ENGINE_HITCH_SCOPE("Load", 0.0, MakeHitchLoadLabel(a_guid));
			BuildIntoSlot<T>(a_guid, _handle, a_pBuildContext);
		}
		else
		{
			// ほかの誰かが実際に組み立てているなら、実体ができるまで待つ。
			// 読込済みならすぐ抜けるので、待ったときだけ記録に出す
			ENGINE_HITCH_SCOPE("LoadWait", 0.2, MakeHitchLoadLabel(a_guid));
			WaitUntilLoaded<T>(_handle);
		}

		return _handle;
	}

	template<typename T>
	inline void ResourceManager::LoadImmediate(Handle<T>& a_outHandle, const Core::GUID& a_guid, const ResourceBuildContext* a_pBuildContext)
	{
		a_outHandle = a_guid.IsValid() ? LoadImmediate<T>(a_guid, a_pBuildContext) : Handle<T>();
		if (!IsValid(a_outHandle)) a_outHandle = {};
	}

	// スロットの確保
	template<typename T>
	inline Handle<T> ResourceManager::RequestSlot(const Core::GUID& a_guid, bool& a_outIsOwner)
	{
		auto& _data = RefData<T>();

		a_outIsOwner = false;

		ReportAssetUsage(a_guid);

		// 読み込み要求の記録 : 読込済みでも数えるので、キャッシュを見る前に通す
		if (m_isRecordingRequests.load(std::memory_order_acquire) && BuildDepth() == 0)
		{
			RecordRequest(a_guid);
		}

		std::lock_guard _lock(_data.cacheMutex);

		auto _it = _data.cache.find(a_guid);
		if (_it != _data.cache.end())
		{
			// 実体が生きているならそれを使う(読込中でも同じハンドルを返す)。
			// 読んである物でも、頼んだ場はこのリソースを使うので記録する
			if (_data.pool.IsValid(_it->second))
			{
				MarkLoadScope<T>(_it->second);
				RecordDependency<T>(_it->second);
				return _it->second;
			}

			// 実体だけ消えた古い登録が残っている : 捨てて取り直す
			_data.cache.erase(_it);
		}

		// 空の実体でスロットを押さえる。
		// ここでハンドルを確定させておくことで、中身ができる前に呼び出し元へ返せる
		const Handle<T> _handle = _data.pool.Add(T());

		// 状態を Loading にしてからキャッシュへ載せる。
		// 逆にすると、中身も状態もできていないハンドルが他スレッドから見えてしまう
		EnsureSlot<T>(_handle.GetIndex());
		if (auto* _pSlot = RefSlot<T>(_handle.GetIndex()))
		{
			_pSlot->scopeMask.store(ToLoadScopeMask(GetCurrentLoadScope()), std::memory_order_release);
			{
				std::lock_guard _depLock(_pSlot->dependencyMutex);
				_pSlot->dependencies.clear();
			}
			// 担当はまだ誰も取っていない(使い回したスロットに前の印を残さない)
			_pSlot->isBuildClaimed.store(false, std::memory_order_release);
			_pSlot->state.store(EResourceState::Loading, std::memory_order_release);
		}
		RecordDependency<T>(_handle);

		_data.cache[a_guid] = _handle;

		// まだ読まれていなかったものを頼んだ : 動いているシーンからなら先読み漏れ。
		// ローダーの中からのもの(モデルの中のメッシュなど)は持ち主と一緒に読まれるので数えない
		if (BuildDepth() == 0)
		{
			ReportUncachedRequest(a_guid);
		}

		a_outIsOwner = true;
		return _handle;
	}

	// ビルドの担当を取る
	template<typename T>
	inline bool ResourceManager::TryClaimBuild(const Handle<T>& a_handle)
	{
		auto* _pSlot = RefSlot<T>(a_handle.GetIndex());
		if (_pSlot == nullptr) return false;

		// 読込済み・失敗済みなら組み立て直さない
		if (_pSlot->state.load(std::memory_order_acquire) != EResourceState::Loading) return false;

		// 先着1本だけが false -> true にできる
		return !_pSlot->isBuildClaimed.exchange(true, std::memory_order_acq_rel);
	}

	// 読み込み完了待ち
	template<typename T>
	inline void ResourceManager::WaitUntilLoaded(const Handle<T>& a_handle)
	{
		const auto* _pSlot = RefSlot<T>(a_handle.GetIndex());
		if (_pSlot == nullptr) return;

		auto& _data = RefData<T>();

		std::unique_lock _lock(_data.cacheMutex);

		_data.loadingCondition.wait(
			_lock,
			[_pSlot]()
			{
				return _pSlot->state.load(std::memory_order_acquire) != EResourceState::Loading;
			}
		);
	}
	// リソースの追加
	template<typename T>
	inline Handle<T> ResourceManager::Add(T&& a_resource)
	{
		auto _handle = RefPool<T>().Add(std::move(a_resource));

		// 出来上がったものを渡されているので、登録した時点で使用可能。預けた場も記録する
		EnsureSlot<T>(_handle.GetIndex());
		if (auto* _pSlot = RefSlot<T>(_handle.GetIndex()))
		{
			_pSlot->scopeMask.store(ToLoadScopeMask(GetCurrentLoadScope()), std::memory_order_release);
			_pSlot->state.store(EResourceState::Ready, std::memory_order_release);
		}
		RecordDependency<T>(_handle);

		return _handle;
	}
	template<typename T>
	inline Handle<T> ResourceManager::AddResourceAndGUID(T&& a_resource, const Core::GUID& a_guid)
	{
		auto _handle = RefPool<T>().Add(std::move(a_resource));
		RegisterCache<T>(_handle, a_guid); // キャッシュにも登録

		// 出来上がったものを渡されているので、登録した時点で使用可能。預けた場も記録する
		EnsureSlot<T>(_handle.GetIndex());
		if (auto* _pSlot = RefSlot<T>(_handle.GetIndex()))
		{
			_pSlot->scopeMask.store(ToLoadScopeMask(GetCurrentLoadScope()), std::memory_order_release);
			_pSlot->state.store(EResourceState::Ready, std::memory_order_release);
		}
		RecordDependency<T>(_handle);

		return _handle;                    // ハンドルを返す
	}
	template<typename T>
	inline void ResourceManager::Remove(const Handle<T>& a_handle)
	{
		// スロットが空くので状態も戻す。
		// 同じ添え字が別のリソースに再利用されたときに、前の状態を引き継がないため
		SetState(a_handle, EResourceState::Empty);

		RefPool<T>().Remove(a_handle);
	}
	template<typename T>
	inline const T* ResourceManager::Get(const Handle<T>&a_handle) const
	{
		return GetPool<T>().Get(a_handle);
	}
	template<typename T>
	inline T* ResourceManager::Ref(const Handle<T>& a_handle)
	{
		return RefPool<T>().Ref(a_handle);
	}

	template<typename T>
	inline void ResourceManager::SweepUnusedInContext(SweepContext& a_context)
	{
		auto& _data = RefData<T>();
		const size_t _poolSize = _data.pool.Size();
		if (_poolSize == 0) return;

		// スロットはプールの大きさまで揃えてから回す
		EnsureSlot<T>(static_cast<uint16_t>(_poolSize - 1));

		for (size_t _i = 0; _i < _poolSize; ++_i)
		{
			const uint16_t _index = static_cast<uint16_t>(_i);

			// 存在チェック
			if (!_data.pool.IsOccupied(_index)) continue;

			auto* _pSlot = RefSlot<T>(_index);
			if (_pSlot == nullptr) continue;

			// 読込中のスロットを消すと、ビルド中の書き込み先を引き抜いてしまう
			if (_pSlot->state.load(std::memory_order_acquire) == EResourceState::Loading) continue;

			// インデックスと世代から正しいハンドルを復元する
			const uint16_t _generation = _data.pool.GetGeneration(_index);
			Handle<T> _targetHandle(_index, _generation);

			// 生きている場からたどれるものは残す
			if (a_context.aliveKeySet.contains(MakeResourceKey(_targetHandle).Pack())) continue;
			++a_context.freedCount;

			// キャッシュ (GUIDマップ) から削除
			{
				std::lock_guard _lock(_data.cacheMutex);
				for (auto _it = _data.cache.begin(); _it != _data.cache.end(); )
				{
					if (_it->second == _targetHandle)
					{
						_it = _data.cache.erase(_it);
					}
					else
					{
						++_it;
					}
				}
			}

			// 実体の後始末はプールのロックの中で行う
			// (自分で後始末を持つ型だけ。持たない型はプールから外すだけでよい)
			if constexpr (requires (T& a_resource) { a_resource.Release(); })
			{
				_data.pool.Write(_targetHandle, [](T& a_resource) { a_resource.Release(); });
			}
			_data.pool.Remove(_targetHandle);

			// 空いたスロットとして状態を戻す
			_pSlot->scopeMask.store(0, std::memory_order_release);
			{
				std::lock_guard _depLock(_pSlot->dependencyMutex);
				_pSlot->dependencies.clear();
			}
			_pSlot->state.store(EResourceState::Empty, std::memory_order_release);
		}
	}

	template<typename T>
	inline ResourceKey ResourceManager::MakeResourceKey(const Handle<T>& a_handle)
	{
		return ResourceKey{ AssetTraits<T>::TYPE, a_handle.GetIndex(), a_handle.GetGeneration() };
	}

	template<typename T>
	inline void ResourceManager::RecordDependency(const Handle<T>& a_handle)
	{
		auto& _stack = BuildStack();
		if (_stack.empty()) return;

		const ResourceKey _parentKey = _stack.back();
		const ResourceKey _childKey = MakeResourceKey(a_handle);
		if (_parentKey == _childKey) return;

		// 組み立て中の親のスロットへ足す(親の型はここでは分からないので、型の一覧から探す)
		ForEachResourceType([this, &_parentKey, &_childKey](auto a_tag)
			{
				using P = typename decltype(a_tag)::type;
				if (AssetTraits<P>::TYPE != _parentKey.type) return;

				auto* _pSlot = RefSlot<P>(_parentKey.index);
				if (!_pSlot) return;

				std::lock_guard _lock(_pSlot->dependencyMutex);
				if (std::find(_pSlot->dependencies.begin(), _pSlot->dependencies.end(), _childKey) == _pSlot->dependencies.end())
				{
					_pSlot->dependencies.push_back(_childKey);
				}
			});
	}

	template<typename T>
	inline void ResourceManager::MarkLoadScope(const Handle<T>& a_handle)
	{
		EnsureSlot<T>(a_handle.GetIndex());
		if (auto* _pSlot = RefSlot<T>(a_handle.GetIndex()))
		{
			_pSlot->scopeMask.fetch_or(ToLoadScopeMask(GetCurrentLoadScope()), std::memory_order_acq_rel);
		}
	}

	template<typename T>
	inline void ResourceManager::ReleaseData()
	{
		auto& _data = RefData<T>();

		//------------------------------------------------------------------
		// まだ誰かが持っているものも、プールごと捨てる前に後始末を通す。
		//
		// プールを空にするだけだとデストラクタしか走らない。
		// メッシュなら BLAS が遅延解放を通らず、GPU が最後のフレームで
		// 使っている最中に最終解放される(デバッグレイヤーが CORRUPTION で止まる)。
		// やり方は SweepUnusedInContext と同じ(自分で後始末を持つ型だけ)
		//------------------------------------------------------------------
		if constexpr (requires (T& a_resource) { a_resource.Release(); })
		{
			const size_t _poolSize = _data.pool.Size();
			for (size_t _i = 0; _i < _poolSize; ++_i)
			{
				const uint16_t _index = static_cast<uint16_t>(_i);
				if (!_data.pool.IsOccupied(_index)) continue;

				Handle<T> _handle(_index, _data.pool.GetGeneration(_index));
				_data.pool.Write(_handle, [](T& a_resource) { a_resource.Release(); });
			}
		}

		_data.pool.Release();

		{
			std::lock_guard _lock(_data.cacheMutex);
			_data.cache.clear();
		}
		// 読み込み待ちで寝ているスレッドを取り残さない
		_data.loadingCondition.notify_all();

		{
			std::unique_lock _lock(_data.slotMutex);
			_data.slots.clear();
		}
	}

	//==========================================================================================
	// リソースの状態
	//==========================================================================================
	template<typename T>
	inline EResourceState ResourceManager::GetState(const Handle<T>& a_handle)
	{
		// 未登録・世代違いのハンドルは状態を持たない扱い
		if (!IsValid(a_handle)) return EResourceState::Empty;

		const auto* _pSlot = RefSlot<T>(a_handle.GetIndex());
		if (_pSlot == nullptr) return EResourceState::Empty;

		return _pSlot->state.load(std::memory_order_acquire);
	}

	template<typename T>
	inline EResourceState ResourceManager::GetState(const Core::GUID& a_guid)
	{
		return GetState<T>(GetCache<T>(a_guid));
	}

	template<typename T>
	inline void ResourceManager::SetState(const Handle<T>& a_handle, EResourceState a_state)
	{
		if (!IsValid(a_handle)) return;

		EnsureSlot<T>(a_handle.GetIndex());

		if (auto* _pSlot = RefSlot<T>(a_handle.GetIndex()))
		{
			_pSlot->state.store(a_state, std::memory_order_release);
		}
	}

	template<typename T>
	inline bool ResourceManager::IsReady(const Handle<T>& a_handle)
	{
		return GetState<T>(a_handle) == EResourceState::Ready;
	}


	// スロットを必要な本数まで伸ばす
	template<typename T>
	inline void ResourceManager::EnsureSlot(uint16_t a_index)
	{
		auto& _data = RefData<T>();
		const size_t _needSize = static_cast<size_t>(a_index) + 1;

		// 足りているなら共有ロックだけで抜ける(ここが大半)
		{
			std::shared_lock _lock(_data.slotMutex);
			if (_data.slots.size() >= _needSize) return;
		}

		std::unique_lock _lock(_data.slotMutex);

		// ロックを取り直す間に他スレッドが伸ばしている可能性があるため、改めて見る
		while (_data.slots.size() < _needSize)
		{
			_data.slots.push_back(std::make_unique<ResourceSlot>());
		}
	}

	// スロットの取り出し
	template<typename T>
	inline ResourceSlot* ResourceManager::RefSlot(uint16_t a_index)
	{
		auto& _data = RefData<T>();

		std::shared_lock _lock(_data.slotMutex);
		if (a_index >= _data.slots.size()) return nullptr;

		// 実体は個別確保しているので、ロックを抜けてもこのポインタは動かない
		return _data.slots[a_index].get();
	}

	// プールの取得
	template<typename T>
	inline const Pool::AtomicItemPool<T>& ResourceManager::GetPool() const
	{
		return GetData<T>().pool;
	}

	// プールの参照
	template<typename T>
	inline Pool::AtomicItemPool<T>& ResourceManager::RefPool()
	{
		return RefData<T>().pool;
	}

	// キャッシュアクセス
	template<typename T>
	inline Handle<T> ResourceManager::GetCache(const Core::GUID& a_guid)
	{
		auto& _data = RefData<T>();

		std::lock_guard _lock(_data.cacheMutex);

		auto _it = _data.cache.find(a_guid);
		if (_it != _data.cache.end())
		{
			return _it->second;
		}
		return Handle<T>();
	}
	template<typename T>
	inline Core::GUID ResourceManager::GetCache(const Handle<T>& a_handle)
	{
		auto& _data = RefData<T>();

		std::lock_guard _lock(_data.cacheMutex);

		for (const auto& [_guid, _h] : _data.cache)
		{
			if (_h == a_handle)
			{
				return _guid;
			}
		}
		ENGINE_LOG("登録されていないハンドルです");
		return Core::GUID();
	}

	template<typename T>
	inline bool ResourceManager::Has(const Core::GUID& a_guid)
	{
		auto& _data = RefData<T>();

		std::lock_guard _lock(_data.cacheMutex);
		return _data.cache.contains(a_guid);
	}

	// ハンドルが使用可能かどうか
	template<typename T>
	inline bool ResourceManager::IsValid(const Handle<T>& a_handle)
	{
		return GetPool<T>().IsValid(a_handle);
	}

	// 型ごとにキャッシュに登録
	template<typename T>
	inline void ResourceManager::RegisterCache(const Handle<T>& a_handle, const Core::GUID& a_guid)
	{
		auto& _data = RefData<T>();

		std::lock_guard _lock(_data.cacheMutex);
		_data.cache[a_guid] = a_handle;
	}

	// 型ごとの管理データ : 一覧に無い型を渡すとコンパイルが止まる
	template<typename T>
	inline ResourceData<T>& ResourceManager::RefData()
	{
		return std::get<ResourceData<T>>(m_resourceDataTuple);
	}
	template<typename T>
	inline const ResourceData<T>& ResourceManager::GetData() const
	{
		return std::get<ResourceData<T>>(m_resourceDataTuple);
	}
}
