#include "AssetDatabase.h"

// メタファイルの読み書きと名前の決まりは AssetMetaIO が持つ
#include "AssetMetaIO.h"
#include "AssetDatabaseInternal.h"

namespace Engine::Resource
{
	using namespace AssetDatabaseInternal;

	void AssetDatabase::Init(
		const std::string& a_assetFilePath,
		bool a_isWatch
	)
	{
		// 初期化
		m_assetsFilePath = a_assetFilePath;
		m_mainThreadId = std::this_thread::get_id();

		m_dirHandle = INVALID_HANDLE_VALUE;

		// 監視しないときはスレッドも立てない(Update は変更が届かないので何もしない)
		if (!a_isWatch) return;

		// ディレクトリ以下の更新検知用にハンドルを作成
		m_dirHandle = CreateFileW(
			String::ToWideString(a_assetFilePath).c_str(),
			FILE_LIST_DIRECTORY,
			FILE_SHARE_READ |
			FILE_SHARE_WRITE |
			FILE_SHARE_DELETE,
			nullptr,
			OPEN_EXISTING,
			FILE_FLAG_BACKUP_SEMANTICS,
			nullptr
		);

		if (m_dirHandle == INVALID_HANDLE_VALUE)
		{
			ENGINE_ERRLOG(false,"[AssetDatabase] ディレクトリ監視の開始に失敗");
			return;
		}

		m_isWatching = true;

		m_fileWatcherThread = std::thread(&AssetDatabase::FileWatch, this);
	}
	void AssetDatabase::Release()
	{
		m_isWatching = false;

		// ハンドルの解放
		if (m_dirHandle != INVALID_HANDLE_VALUE)
		{
			CancelIoEx(m_dirHandle, nullptr);
			CloseHandle(m_dirHandle);
			m_dirHandle = INVALID_HANDLE_VALUE;
		}

		// 監視スレッドの終了
		if (m_fileWatcherThread.joinable())
		{
			m_fileWatcherThread.join();
		}
	}
	Core::GUID AssetDatabase::AddMetaData(const std::string& a_baseFilePath, EAssetType a_type)
	{
		CheckMainThread("AddMetaData");

		// 拡張子なしの論理パス
		const std::filesystem::path _basePath(a_baseFilePath);
		std::filesystem::create_directories(_basePath.parent_path());	// 親フォルダを作成
		const std::string _normBasePath = _basePath.lexically_normal().generic_string();

		// すでに登録されている(同じベースパスと種別)なら、その GUID をそのまま返す
		const std::string _key = MakeAssetKey(_normBasePath, a_type);
		for (const auto& [_guid, _registered] : m_assetMap)
		{
			if (MakeAssetKey(_registered.filePath, _registered.type) == _key) return _guid;
		}

		//----------------------------------------------------------------------
		// 元ファイルはまだ無いので、その種別で最初に選ばれる拡張子の名前で作る。
		// 実際に置かれたファイルが違えば(.ojmtrl のつもりが .obmtrl だけ、など)、
		// 監視が拾ったところで ApplyChangedAssets がメタファイルの名前を合わせ直す
		//----------------------------------------------------------------------
		AssetProperty _prop = {};
		_prop.filePath = _normBasePath;
		_prop.fileName = _basePath.filename().string();
		_prop.type = a_type;
		_prop.sourceExtension = AssetMetaIO::ChooseSourceExtension(a_type, {});

		const std::filesystem::path _metaPath = MetaPathOf(_prop);

		// すでにメタファイルがあれば(書き出し直しなど)その GUID を使う
		AssetMeta _meta = {};
		if (const auto _existing = AssetMetaIO::Read(_metaPath); _existing && _existing->guid.IsValid() && _existing->type == a_type)
		{
			_meta = *_existing;
		}
		else
		{
			_meta.guid.Create();
		}
		_meta.version = ASSET_META_VERSION;
		_meta.type = a_type;
		_meta.sourceExtension = _prop.sourceExtension;
		_meta.files = FilterExisting(_normBasePath, a_type, _meta.files);
		AssetMetaIO::Write(_metaPath, _meta);

		// -----------------------------------------------------
		// ランタイムデータの作成と更新
		// -----------------------------------------------------
		_prop.guid = _meta.guid;
		_prop.extensionsVec = _meta.files;
		UpsertPropertyInternal(_prop);

		// -----------------------------------------------------
		// ツリー階層構造の再構築と、読み取り用の写しの差し替え
		// (書き出す中身へすぐ GUID を書くので、ほかのスレッドからもすぐ引けるようにする)
		// -----------------------------------------------------
		RefreshAssetTree();
		PublishSnapshot();

		return _prop.guid;
	}
	bool AssetDatabase::IsValid(const Core::GUID& a_guid) const
	{
		return LoadSnapshot()->assetMap.contains(a_guid);
	}
	void AssetDatabase::CreateMetaFileForAllAssets()
	{
		CheckMainThread("CreateMetaFileForAllAssets");
		CreateMetaFileForAllAssetsInternal();
	}
	void AssetDatabase::CreateMetaFileForAllAssetsInternal()
	{
		//----------------------------------------------------------------------
		// 1) ディスクのファイルを「ベースパスと種別」ごとにまとめる
		//
		// 同じ名前でも種別が違えば別のアセット(Sand.gltf と sand.png)。
		// 同じ種別の拡張子違い(.gltf と変換した .obmdl、.png と .dds)は1件にまとめ、
		// メタファイルは元ファイルの名前で1つだけ作る(Sand.gltf.assetmeta)。
		// ベースパスの綴りは、最初に見つけたものを使う
		//----------------------------------------------------------------------
		std::map<std::string, AssetGroup> _assetGroups;
		std::vector<std::filesystem::path> _metaPathVec = {};

		for (const std::filesystem::directory_entry& _entry : std::filesystem::recursive_directory_iterator(m_assetsFilePath))
		{
			if (!_entry.is_regular_file()) continue;

			const std::string _ext = _entry.path().extension().string();
			if (_ext == AssetMetaIO::META_EXTENSION)
			{
				_metaPathVec.push_back(_entry.path());
				continue;
			}

			const EAssetType _type = GetAssetType(_entry.path());
			if (_type == EAssetType::Unknown) continue;

			const std::string _basePathStr = MakeBasePath(_entry.path());
			AssetGroup& _group = _assetGroups[MakeAssetKey(_basePathStr, _type)];
			if (_group.basePath.empty())
			{
				_group.basePath = _basePathStr;
				_group.fileName = _entry.path().stem().string();
				_group.type = _type;
			}
			_group.extensions.push_back(_ext);
		}

		//----------------------------------------------------------------------
		// 2) 今あるメタファイルを、指しているアセットのキーで引けるようにする
		//----------------------------------------------------------------------
		struct FoundMeta
		{
			std::filesystem::path	path = {};
			AssetMeta				meta = {};
		};
		std::unordered_map<std::string, FoundMeta> _foundMetaMap = {};

		for (const auto& _metaPath : _metaPathVec)
		{
			const auto _meta = AssetMetaIO::Read(_metaPath);
			if (!_meta || !_meta->guid.IsValid()) continue;

			const auto _name = AssetMetaIO::ParseMetaPath(_metaPath);
			const std::string _key = MakeAssetKey(_name.basePath, _meta->type);
			_foundMetaMap.emplace(_key, FoundMeta{ _metaPath, *_meta });
		}

		//----------------------------------------------------------------------
		// 3) アセットごとに今の形のメタファイルを書く
		//
		// 見つかったメタファイルの GUID を引き継ぐので、シーンなどの参照は切れない。
		// 名前が変わる(元ファイルが変わった)ときは前のものを消す。
		// どのアセットにも当たらないメタファイル(実体が無い)は触らない
		//----------------------------------------------------------------------
		size_t _migratedCount = 0;
		size_t _createdCount = 0;
		for (const auto& [_key, _group] : _assetGroups)
		{
			AssetMeta _meta = {};
			std::filesystem::path _oldMetaPath = {};

			if (auto _it = _foundMetaMap.find(_key); _it != _foundMetaMap.end())
			{
				_meta = _it->second.meta;
				_oldMetaPath = _it->second.path;
			}
			else
			{
				_meta.guid.Create();
				++_createdCount;
			}

			_meta.version = ASSET_META_VERSION;
			_meta.type = _group.type;
			_meta.files = _group.extensions;
			_meta.sourceExtension = AssetMetaIO::ChooseSourceExtension(_group.type, _group.extensions);

			const std::filesystem::path _metaPath = AssetMetaIO::MakeMetaPath(_group.basePath, _meta.sourceExtension);
			AssetMetaIO::Write(_metaPath, _meta);

			if (RemoveOldMeta(_oldMetaPath, _metaPath)) ++_migratedCount;
		}

		if (_migratedCount > 0)
		{
			ENGINE_LOG("[AssetDatabase] メタファイルを元ファイルの名前に合わせて書き直しました : %zu 件", _migratedCount);
		}
		if (_createdCount > 0)
		{
			ENGINE_LOG("[AssetDatabase] メタファイルを新しく作りました : %zu 件", _createdCount);
		}
	}

	void AssetDatabase::Update()
	{
		CheckMainThread("Update");

		//----------------------------------------------------------------------
		// 監視スレッドが積んだ通知を受け取る
		//
		// 受け取ったら監視スレッドとはもう何も分け合わない。
		// 読み解き(どのアセットのどの拡張子か)から反映までを、ここで続けて行う
		//----------------------------------------------------------------------
		std::vector<AssetWatchEvent> _eventVec = {};
		{
			std::lock_guard _lock(m_eventMutex);
			_eventVec.swap(m_eventQueue);
		}

		// 届いたものも、消すのを待っているものも無ければ何もしない
		if (_eventVec.empty() && !m_hasPendingWork) return;

		for (const AssetWatchEvent& _event : _eventVec)
		{
			HandleWatchEvent(_event);
		}

		//----------------------------------------------------------------------
		// 全体の読み直し
		//
		// フォルダの移動・削除や通知のあふれは、中身のファイルごとの通知が届かない。
		// 個別には追えないので、ディスクから丸ごと作り直す。
		// フォルダごと動いたメタファイルは一緒に動いているので、GUID はそのまま残る
		//----------------------------------------------------------------------
		if (m_isRescanRequested)
		{
			m_isRescanRequested = false;
			m_hasPendingWork = false;
			m_typeAssetGroupTemp.clear();
			m_changedAssetPropMap.clear();
			m_movedAssetVec.clear();
			m_emptiedTimeMap.clear();

			// 消している途中のフォルダを辿ると例外になることがある。そのときは次のフレームでやり直す
			try
			{
				CreateMetaFileForAllAssetsInternal();
				CreateRuntimeDataInternal(false);
			}
			catch (const std::filesystem::filesystem_error& _e)
			{
				ENGINE_WARNING("[AssetDatabase] 読み直しに失敗しました。次のフレームでやり直します : %s", _e.what());
				m_isRescanRequested = true;
				m_hasPendingWork = true;
				return;
			}

			PublishSnapshot();
			ENGINE_LOG("[AssetDatabase] アセットフォルダを読み直しました(%zu 件)", m_assetMap.size());
			return;
		}

		// 名前の変更 → 既存の増減 → 新規、の順。
		// 先に名前を変えておかないと、移し先のパスで届いた変更を拾えない
		ApplyMovedAssets();
		const bool _isWaiting = ApplyChangedAssets();
		ApplyAddedGroups();

		// -----------------------------------------------------
		// ツリー階層構造の再構築と、読み取り用の写しの差し替え
		// -----------------------------------------------------
		RefreshAssetTree();
		PublishSnapshot();

		m_typeAssetGroupTemp.clear();

		// 消すのを待っているものがあれば、次のフレームもここを通す
		m_hasPendingWork = _isWaiting;
	}

	void AssetDatabase::CreateRuntimeData()
	{
		CheckMainThread("CreateRuntimeData");
		CreateRuntimeDataInternal();
		PublishSnapshot();
	}
	void AssetDatabase::CreateRuntimeDataInternal(bool a_isListSkipped)
	{
		m_assetMap.clear();
		for (auto& _metaVec : m_typeMetaMap) _metaVec.clear();

		size_t _skippedCount = 0;	// 実体の無いメタファイルの数

		// 指定フォルダ以下のメタファイルをすべて検索
		for (auto& _entry : std::filesystem::recursive_directory_iterator(m_assetsFilePath))
		{
			// 通常ファイルでない ・ メタファイルではない
			if (_entry.is_regular_file() == false) continue;
			if (_entry.path().extension().string() != AssetMetaIO::META_EXTENSION) continue;

			// メタファイルの読み込み
			const auto _meta = AssetMetaIO::Read(_entry.path());
			if (!_meta) continue;

			// ベースパスと元ファイルの拡張子は名前から読む
			const auto _name = AssetMetaIO::ParseMetaPath(_entry.path());

			// アセットプロパティの作成
			AssetProperty _property = {};
			_property.filePath = _name.basePath;
			_property.fileName = std::filesystem::path(_name.basePath).filename().string();
			_property.type = _meta->type;
			_property.guid = _meta->guid;

			//----------------------------------------------------------------------
			// 拡張子リストの復元 : 実体があり、扱える拡張子のものだけ
			//
			// メタファイルだけ残っているアセット(実体を消した・名前を変えた)を
			// 復活させると、存在しないパスを返して読み込みに失敗する。
			// 扱えない拡張子(登録を外した .fbx など)・種別の違う拡張子も、読めないので載せない
			//----------------------------------------------------------------------
			_property.extensionsVec = FilterExisting(_name.basePath, _property.type, _meta->files);

			if (_property.extensionsVec.empty())
			{
				++_skippedCount;
				if (a_isListSkipped)
				{
					ENGINE_WARNING("[AssetDatabase] 実体の無いメタファイルを読み飛ばしました : %s", _entry.path().string().c_str());
				}
				continue;
			}

			_property.sourceExtension = _name.sourceExtension.empty()
				? AssetMetaIO::ChooseSourceExtension(_property.type, _property.extensionsVec)
				: _name.sourceExtension;

			// 同じ GUID のメタファイルが2つある(フォルダを写した、など) : 先に見つけた方を使う
			if (m_assetMap.contains(_property.guid))
			{
				ENGINE_WARNING("[AssetDatabase] GUID が重なっているメタファイルを読み飛ばしました(写したフォルダなら GUID を振り直してください) : %s",
					_entry.path().string().c_str());
				continue;
			}

			// GUIDをキーにして登録
			m_assetMap[_property.guid] = _property;

			// 拡張子ごとにメタ配列を作成
			m_typeMetaMap[TypeIndex(_property.type)].push_back(_property);
		}

		// 一つずつは起動時に出しているので、読み直しでは数だけにする
		if (!a_isListSkipped && _skippedCount > 0)
		{
			ENGINE_LOG("[AssetDatabase] 実体の無いメタファイルを %zu 件読み飛ばしました", _skippedCount);
		}

		// 階層構造の作成
		RefreshAssetTree();
	}

	std::string AssetDatabase::GetFilePathFromGUID(const std::string& a_guid) const
	{
		Core::GUID _guid = {};
		_guid.FromString(a_guid);
		return GetFilePathFromGUID(_guid);
	}

	std::string AssetDatabase::GetFilePathFromGUID(const Core::GUID& a_guid) const
	{
		const auto _snapshot = LoadSnapshot();
		auto _it = _snapshot->assetMap.find(a_guid);
		return _it != _snapshot->assetMap.end() ? MakeFilePath(_it->second) : "";
	}

	std::string AssetDatabase::MakeFilePath(const AssetProperty& a_prop)
	{
		// 最適な拡張子を探して結合する (.ob > .oj > 元データの順)
		const AssetTypeInfo& _typeInfo = GetAssetTypeInfo(a_prop.type);

		// 1. 優先する独自形式 (.ob系, .oj系) があれば、表の並びの順に返す
		for (std::string_view _priorExt : _typeInfo.priorExtensions)
		{
			for (const auto& _ext : a_prop.extensionsVec)
			{
				if (std::string_view(_ext).starts_with(_priorExt)) return a_prop.filePath + _ext;
			}
		}

		// 2. なければそのほかの拡張子 (.gltf等) を、持っている順に返す
		for (const auto& _ext : a_prop.extensionsVec)
		{
			for (std::string_view _otherExt : _typeInfo.extensions)
			{
				if (_ext == _otherExt) return a_prop.filePath + _ext;
			}
		}

		// 万が一解決できなかった場合は、持っている最初の拡張子をとりあえず付ける
		if (!a_prop.extensionsVec.empty())
		{
			return a_prop.filePath + a_prop.extensionsVec[0];
		}

		return a_prop.filePath; // 最終手段
	}

	std::string AssetDatabase::GetBaseFilePathFromGUID(const Core::GUID& a_guid) const
	{
		const auto _snapshot = LoadSnapshot();
		auto _it = _snapshot->assetMap.find(a_guid);
		return _it != _snapshot->assetMap.end() ? _it->second.filePath : "";
	}

	std::string AssetDatabase::GetFileNameFromGUID(const Core::GUID& a_guid) const
	{
		const auto _snapshot = LoadSnapshot();
		auto _it = _snapshot->assetMap.find(a_guid);
		return _it != _snapshot->assetMap.end() ? _it->second.fileName : "";
	}

	EAssetType AssetDatabase::GetTypeFromGUID(const Core::GUID& a_guid) const
	{
		const auto _snapshot = LoadSnapshot();
		auto _it = _snapshot->assetMap.find(a_guid);
		return _it != _snapshot->assetMap.end() ? _it->second.type : EAssetType::Unknown;
	}

	Core::GUID AssetDatabase::GetGUIDFromFilePath(const std::string& a_path) const
	{
		return FindGUIDByPath(*LoadSnapshot(), a_path);
	}

	Core::GUID AssetDatabase::FindGUIDByPath(const AssetSnapshot& a_snapshot, const std::string& a_path)
	{
		// 入力されたパスから拡張子を取り除き、ベースパスとして正規化する
		const std::filesystem::path _path(a_path);
		auto _it = a_snapshot.pathIndex.find(ToLowerPath(MakeBasePath(_path)));
		if (_it == a_snapshot.pathIndex.end() || _it->second.empty()) return Core::DEFAULT_GUID;

		//----------------------------------------------------------------------
		// 同じ名前に別種のアセットがある(Sand.gltf と sand.png)ときは拡張子の種別で選ぶ。
		// マテリアルがテクスチャを "…/sand.png" で引いたときに、モデルを掴まないため
		//----------------------------------------------------------------------
		const EAssetType _extType = GetAssetType(_path);
		if (_extType != EAssetType::Unknown)
		{
			for (const Core::GUID& _guid : _it->second)
			{
				auto _propIt = a_snapshot.assetMap.find(_guid);
				if (_propIt != a_snapshot.assetMap.end() && _propIt->second.type == _extType) return _guid;
			}
		}

		return _it->second.front();
	}

	std::optional<AssetProperty> AssetDatabase::GetAssetPropertyCopy(const Core::GUID& a_guid) const
	{
		const auto _snapshot = LoadSnapshot();
		auto _it = _snapshot->assetMap.find(a_guid);
		if (_it == _snapshot->assetMap.end()) return std::nullopt;
		return _it->second;
	}

	std::optional<AssetProperty> AssetDatabase::GetAssetPropertyCopy(const std::string& a_filePath) const
	{
		const auto _snapshot = LoadSnapshot();
		auto _it = _snapshot->assetMap.find(FindGUIDByPath(*_snapshot, a_filePath));
		if (_it == _snapshot->assetMap.end()) return std::nullopt;
		return _it->second;
	}

	const AssetNode& AssetDatabase::GetAssetRootNode() const
	{
		CheckMainThread("GetAssetRootNode");
		return m_assetRootNode;
	}

	std::span<const AssetProperty> AssetDatabase::GetTypeMetaVec(EAssetType a_type) const
	{
		CheckMainThread("GetTypeMetaVec");
		const size_t _index = TypeIndex(a_type);
		if (_index >= m_typeMetaMap.size()) return std::span<const AssetProperty>();
		return m_typeMetaMap[_index];
	}

	const AssetProperty* AssetDatabase::GetAssetProperty(const Core::GUID& a_guid) const
	{
		CheckMainThread("GetAssetProperty");
		const AssetProperty* _pProp = FindPropertyInternal(a_guid);
		if (_pProp) return _pProp;

		// 空の GUID は「未設定」なので探し損ねではない(エディターが毎フレーム引くと流れ続ける)
		if (a_guid.IsValid())
		{
			ENGINE_LOG("アセットが見つかりませんでした : %s",a_guid.String().c_str());
		}
		return nullptr;
	}

	const AssetProperty* AssetDatabase::GetAssetProperty(const std::string& a_filePath) const
	{
		CheckMainThread("GetAssetProperty");

		// 写しは本体と同じ中身(本体を変えたら必ず差し替えている)なので、GUID は写しで引く
		return FindPropertyInternal(FindGUIDByPath(*LoadSnapshot(), a_filePath));
	}

	AssetProperty* AssetDatabase::FindAssetProperty(const Core::GUID& a_guid)
	{
		CheckMainThread("FindAssetProperty");
		auto _it = m_assetMap.find(a_guid);
		if (_it == m_assetMap.end()) return nullptr;

		return &_it->second;
	}

	const AssetProperty* AssetDatabase::FindPropertyInternal(const Core::GUID& a_guid) const
	{
		auto _it = m_assetMap.find(a_guid);
		if (_it == m_assetMap.end()) return nullptr;

		return &_it->second;
	}

	void AssetDatabase::PublishSnapshot()
	{
		//----------------------------------------------------------------------
		// 本体を写して新しい写しを作り、まとめて差し替える。
		// 読んでいる途中のスレッドは前の写しを持ったままなので、足元が崩れない
		// (前の写しは、最後に持っていた人が手放したところで消える)
		//----------------------------------------------------------------------
		auto _snapshot = std::make_shared<AssetSnapshot>();
		_snapshot->assetMap = m_assetMap;
		_snapshot->pathIndex.reserve(m_assetMap.size());
		for (const auto& [_guid, _prop] : m_assetMap)
		{
			_snapshot->pathIndex[ToLowerPath(_prop.filePath)].push_back(_guid);
		}

		m_snapshot.store(std::move(_snapshot), std::memory_order_release);
	}

	std::shared_ptr<const AssetSnapshot> AssetDatabase::LoadSnapshot() const
	{
		auto _snapshot = m_snapshot.load(std::memory_order_acquire);
		if (_snapshot) return _snapshot;

		// まだ作られていない(起動の途中) : 空の写しを返す
		static const auto s_emptySnapshot = std::make_shared<const AssetSnapshot>();
		return s_emptySnapshot;
	}

	void AssetDatabase::CheckMainThread(const char* a_funcName) const
	{
		if (std::this_thread::get_id() == m_mainThreadId) return;
		if (m_isThreadWarned.exchange(true)) return;

		ENGINE_WARNING("[AssetDatabase] メインスレッド専用の関数がほかのスレッドから呼ばれました : %s"
			"(ワーカーからは値で返す関数を使うこと)", a_funcName);
	}

	void AssetDatabase::UpsertPropertyInternal(const AssetProperty& a_prop)
	{
		//----------------------------------------------------------------------
		// 本体と種別ごとの一覧は同じ中身を2か所に持っているので、必ずここを通してそろえる。
		// 本体への代入は既存の要素を上書きするだけなので、ツリーが持つポインタは動かない
		//----------------------------------------------------------------------
		auto _oldIt = m_assetMap.find(a_prop.guid);
		if (_oldIt != m_assetMap.end() && _oldIt->second.type != a_prop.type)
		{
			// 種別が変わった : 前の種別の一覧から抜く
			std::erase_if(m_typeMetaMap[TypeIndex(_oldIt->second.type)],
				[&a_prop](const AssetProperty& a_p) { return a_p.guid == a_prop.guid; });
		}

		m_assetMap[a_prop.guid] = a_prop;

		auto& _metaVec = m_typeMetaMap[TypeIndex(a_prop.type)];
		auto _it = std::find_if(_metaVec.begin(), _metaVec.end(), [&a_prop](const AssetProperty& a_p) { return a_p.guid == a_prop.guid; });
		if (_it != _metaVec.end())
		{
			*_it = a_prop; // 既存なら上書き
		}
		else
		{
			_metaVec.push_back(a_prop); // 新規なら追加
		}
	}

	void AssetDatabase::ErasePropertyInternal(const Core::GUID& a_guid)
	{
		auto _it = m_assetMap.find(a_guid);
		if (_it == m_assetMap.end()) return;

		// タイプ別の配列からも取り除く(アセット選択の一覧に残さない)
		std::erase_if(m_typeMetaMap[TypeIndex(_it->second.type)],
			[&a_guid](const AssetProperty& a_prop) { return a_prop.guid == a_guid; });

		m_assetMap.erase(_it);
	}

	bool AssetDatabase::IsSupported(const std::filesystem::path& a_filepath)
	{
		return GetAssetType(a_filepath) != EAssetType::Unknown;
	}
	void AssetDatabase::RefreshAssetTree()
	{
		// 階層構造リセット
		m_assetRootNode.Clear();

		for (auto& [_type, _prop] : m_assetMap)
		{
			AssetNode* _pCurrent = &m_assetRootNode;
			std::filesystem::path _path(_prop.filePath);

			// ベースパスからの相対パスへの変換
			auto _relPath = std::filesystem::relative(_path, m_assetsFilePath);

			// フォルダ階層を辿る
			for (auto& _part : _relPath.parent_path())
			{
				std::string _folderName = _part.string();
				if (_folderName == "." || _folderName == "..") continue;
				_pCurrent = &_pCurrent->children[_folderName];
			}

			// アセットを追加
			_pCurrent->assets.push_back(&_prop);
		}

		return;
	}
	EAssetType AssetDatabase::GetAssetType(const std::filesystem::path& a_filePath)
	{
		// 拡張子だけが渡されたとき(".png")は、それ自体を拡張子として見る。
		// path(".png") はドットで始まるファイル名として扱われ、extension() が空になるため
		std::string _fileExt = a_filePath.extension().string();
		if (_fileExt.empty())
		{
			const std::string _name = a_filePath.filename().string();
			if (!_name.empty() && _name.front() == '.') _fileExt = _name;
		}

		// 種別の表から引く(扱えない拡張子なら Unknown)
		return FindAssetTypeByExtension(_fileExt);
	}
}
