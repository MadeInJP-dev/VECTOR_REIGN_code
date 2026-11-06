#include "AssetDatabase.h"

// メタファイルの読み書きと名前の決まりは AssetMetaIO が持つ
#include "AssetMetaIO.h"

namespace Engine::Resource
{
	namespace
	{
		//----------------------------------------------------------------------
		// パスを小文字化する
		//----------------------------------------------------------------------
		// Windowsのファイルシステムは大文字小文字を区別しないので、
		// 「同じファイルを指しているか」を文字列で判定したいときはこれを通す。
		// 表示や実際のファイル操作には元の綴りを使うこと。
		//----------------------------------------------------------------------
		std::string ToLowerPath(const std::string& a_path)
		{
			std::string _result = a_path;
			std::transform(_result.begin(), _result.end(), _result.begin(),
				[](unsigned char a_c) { return static_cast<char>(std::tolower(a_c)); });

			return _result;
		}

		/// <summary>
		/// 種別ごとの一覧の添え字
		/// </summary>
		/// <param name="a_type">種別</param>
		/// <returns>m_typeMetaMap の添え字</returns>
		constexpr size_t TypeIndex(EAssetType a_type)
		{
			return static_cast<size_t>(a_type);
		}

		/// <summary>
		/// 拡張子を外したベースパスを、区切り "/" の正規化した形で作る
		/// </summary>
		/// <param name="a_filePath">ファイルパス</param>
		/// <returns>拡張子なしのベースパス</returns>
		std::string MakeBasePath(const std::filesystem::path& a_filePath)
		{
			const std::filesystem::path _basePath = a_filePath.parent_path() / a_filePath.stem();
			return _basePath.lexically_normal().generic_string();
		}

		/// <summary>
		/// アセット1件を見分けるキー : 小文字化したベースパスと種別
		/// </summary>
		/// <remarks>
		/// 同じ名前でも種別が違えば別のアセット(Sand.gltf と sand.png)。
		/// Windows は大文字小文字を区別しないので、ベースパスは小文字にそろえる
		/// </remarks>
		/// <param name="a_basePath">拡張子なしのベースパス</param>
		/// <param name="a_type">種別</param>
		/// <returns>キー</returns>
		std::string MakeAssetKey(const std::string& a_basePath, EAssetType a_type)
		{
			return ToLowerPath(a_basePath) + "|" + GetAssetTypeName(a_type);
		}

		/// <summary>
		/// アセットのメタファイルのパス
		/// </summary>
		/// <param name="a_prop">アセット</param>
		/// <returns>ベースパス + 元ファイルの拡張子 + .assetmeta</returns>
		std::filesystem::path MetaPathOf(const AssetProperty& a_prop)
		{
			return AssetMetaIO::MakeMetaPath(a_prop.filePath, a_prop.sourceExtension);
		}

		/// <summary>
		/// 同じファイルを指すパスか(大文字小文字は見ない)
		/// </summary>
		/// <param name="a_lhs">パス</param>
		/// <param name="a_rhs">パス</param>
		/// <returns>同じなら true</returns>
		bool IsSamePath(const std::filesystem::path& a_lhs, const std::filesystem::path& a_rhs)
		{
			return ToLowerPath(a_lhs.lexically_normal().generic_string()) == ToLowerPath(a_rhs.lexically_normal().generic_string());
		}

		/// <summary>
		/// 拡張子の並びから、実体があってその種別の拡張子のものだけを残す
		/// </summary>
		/// <remarks>
		/// 種別の違う拡張子は落とす。古い形のメタファイルは別種のファイルを1件にまとめていた
		/// (Type は Model なのに Files が .png)ので、そのまま載せると読めないアセットが出来る
		/// </remarks>
		/// <param name="a_basePath">拡張子なしのベースパス</param>
		/// <param name="a_type">アセットの種別</param>
		/// <param name="a_extensions">拡張子の並び</param>
		/// <returns>残った拡張子(並びは保つ・重なりは除く)</returns>
		std::vector<std::string> FilterExisting(const std::string& a_basePath, EAssetType a_type, const std::vector<std::string>& a_extensions)
		{
			std::vector<std::string> _result = {};
			for (const auto& _ext : a_extensions)
			{
				if (FindAssetTypeByExtension(_ext) != a_type) continue;
				if (std::find(_result.begin(), _result.end(), _ext) != _result.end()) continue;

				std::error_code _ec;
				if (!std::filesystem::exists(a_basePath + _ext, _ec)) continue;

				_result.push_back(_ext);
			}
			return _result;
		}

		/// <summary>
		/// 前のメタファイルを消す(名前が変わったとき)。今書いたものと同じファイルなら消さない
		/// </summary>
		/// <param name="a_oldPath">前のメタファイル</param>
		/// <param name="a_newPath">今書いたメタファイル</param>
		/// <returns>消したら true</returns>
		bool RemoveOldMeta(const std::filesystem::path& a_oldPath, const std::filesystem::path& a_newPath)
		{
			if (a_oldPath.empty() || IsSamePath(a_oldPath, a_newPath)) return false;

			std::error_code _ec;
			return std::filesystem::remove(a_oldPath, _ec);
		}
	}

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
		//
		// 古い形(Version 1 : Sand.assetmeta)は名前に元ファイルの拡張子が無いので、
		// 中に書いてある種別と合わせてキーを作る。今の形と古い形の両方があれば今の形を使う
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

			const auto _name = AssetMetaIO::ParseMetaPath(_metaPath, _meta->version);
			const std::string _key = MakeAssetKey(_name.basePath, _meta->type);

			auto _it = _foundMetaMap.find(_key);
			if (_it == _foundMetaMap.end() ||
				(_it->second.meta.version < ASSET_META_VERSION && _meta->version >= ASSET_META_VERSION))
			{
				_foundMetaMap[_key] = FoundMeta{ _metaPath, *_meta };
			}
		}

		//----------------------------------------------------------------------
		// 3) アセットごとに今の形のメタファイルを書く
		//
		// 見つかったメタファイルの GUID を引き継ぐので、シーンなどの参照は切れない。
		// 名前が変わる(古い形からの移し替え・元ファイルが変わった)ときは前のものを消す。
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
			ENGINE_LOG("[AssetDatabase] メタファイルを今の形(元ファイル1つに1つ)へ移しました : %zu 件", _migratedCount);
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

	void AssetDatabase::HandleWatchEvent(const AssetWatchEvent& a_event)
	{
		switch (a_event.action)
		{
		case AssetWatchEvent::EAction::Added:
		{
			//------------------------------------------------------------------
			// フォルダを持ち込んだときは中身の通知が来ないことがある。
			// 扱えるファイルが入っているときだけ全体を読み直す
			// (空のフォルダを作っただけなら、後から中身の通知が届く)
			//------------------------------------------------------------------
			std::error_code _ec;
			if (std::filesystem::is_directory(a_event.path, _ec))
			{
				bool _hasAsset = false;
				for (auto _it = std::filesystem::recursive_directory_iterator(a_event.path, _ec);
					!_ec && _it != std::filesystem::recursive_directory_iterator(); _it.increment(_ec))
				{
					if (_it->is_regular_file(_ec) && IsSupported(_it->path()))
					{
						_hasAsset = true;
						break;
					}
				}
				if (_hasAsset) RequestRescan("アセットの入ったフォルダが追加されました");
				break;
			}

			AddFileProperty(a_event.path);
			break;
		}
		case AssetWatchEvent::EAction::Removed:
		{
			// フォルダを消したときは中身の通知が来ない。
			// もう無いので種類は引けないため、アセットを含むフォルダだったかで見分ける
			if (GetAssetType(a_event.path) == EAssetType::Unknown && IsKnownDirectory(a_event.path))
			{
				RequestRescan("フォルダが削除されました");
				break;
			}

			RemoveFileProperty(a_event.path);
			break;
		}
		case AssetWatchEvent::EAction::Renamed:
		{
			RenameFileProperty(a_event.oldPath, a_event.path);
			break;
		}
		case AssetWatchEvent::EAction::Rescan:
		{
			RequestRescan("変更の通知があふれました");
			break;
		}
		}
	}

	void AssetDatabase::ApplyMovedAssets()
	{
		for (const AssetMove& _move : m_movedAssetVec)
		{
			auto _it = m_assetMap.find(_move.guid);
			if (_it == m_assetMap.end()) continue;

			AssetProperty _prop = _it->second;

			//----------------------------------------------------------------------
			// メタファイルを一緒に動かす
			//
			// 動かさないと次の起動で新しい名前に別の GUID が振られ、
			// このアセットを指している参照がすべて切れる。
			// 動かすのは拡張子が同じ名前変更だけなので、元ファイルの拡張子はそのまま。
			// 動かした通知も届くが、.assetmeta は登録タイプに無いので無視される
			//----------------------------------------------------------------------
			const std::filesystem::path _oldMeta = MetaPathOf(_prop);
			const std::filesystem::path _newMeta = AssetMetaIO::MakeMetaPath(_move.newBasePath, _prop.sourceExtension);

			std::error_code _ec;
			std::filesystem::rename(_oldMeta, _newMeta, _ec);
			if (_ec)
			{
				ENGINE_WARNING(
					"[AssetDatabase] メタファイルを動かせませんでした(次の起動で GUID が変わります) : %s -> %s",
					_oldMeta.string().c_str(), _newMeta.string().c_str());
			}

			ENGINE_LOG("[AssetDatabase] 名前の変更 : %s -> %s", _prop.filePath.c_str(), _move.newBasePath.c_str());

			_prop.filePath = _move.newBasePath;
			_prop.fileName = _move.newFileName;
			UpsertPropertyInternal(_prop);
		}
		m_movedAssetVec.clear();
	}

	bool AssetDatabase::ApplyChangedAssets()
	{
		const auto _now = std::chrono::steady_clock::now();
		bool _isWaiting = false;

		for (auto _it = m_changedAssetPropMap.begin(); _it != m_changedAssetPropMap.end(); )
		{
			const Core::GUID _guid = _it->first;
			AssetProperty _prop = _it->second;

			// 登録されている拡張子がなければ、メタデータを必要とする実データが消えている
			if (_prop.extensionsVec.empty())
			{
				//------------------------------------------------------------------
				// 少しだけ待ってから消す
				//
				// 退避名へ変えてから戻す保存の仕方だと、一度消えてすぐ戻ってくる。
				// 待っている間に戻ってくれば、AddFileProperty がこの保留へ拡張子を足し直す
				//------------------------------------------------------------------
				const auto [_timeIt, _isFirst] = m_emptiedTimeMap.try_emplace(_guid, _now);
				const std::chrono::duration<double> _elapsed = _now - _timeIt->second;
				if (_elapsed.count() < EMPTY_ASSET_GRACE_SECONDS)
				{
					_isWaiting = true;
					++_it;
					continue;
				}
				m_emptiedTimeMap.erase(_timeIt);

				//------------------------------------------------------------------
				// 実体が無くなったのでメタファイルも消す
				//
				// 残すと次の起動で、実体の無いメタファイルとして読み飛ばされ続ける。
				// 消したメタファイル自身も通知として返ってくるが、
				// .assetmeta は登録タイプに無いので GetAssetType が弾く
				//------------------------------------------------------------------
				std::error_code _ec;
				std::filesystem::remove(MetaPathOf(_prop), _ec);

				ErasePropertyInternal(_guid);
				_it = m_changedAssetPropMap.erase(_it);
				continue;
			}
			m_emptiedTimeMap.erase(_guid);

			//----------------------------------------------------------------------
			// 元ファイルを選び直す
			//
			// 元ファイルが増えた・消えた(.dds だけだったところへ .png を置いた、.gltf を消して
			// .obmdl だけ残した)ときは、メタファイルの名前も合わせて付け直す。GUID はそのまま
			//----------------------------------------------------------------------
			const std::filesystem::path _oldMetaPath = MetaPathOf(_prop);
			_prop.sourceExtension = AssetMetaIO::ChooseSourceExtension(_prop.type, _prop.extensionsVec);
			const std::filesystem::path _newMetaPath = MetaPathOf(_prop);

			// 前のメタファイルを土台にする(依存・インポート設定などを残す)
			AssetMeta _meta = AssetMetaIO::Read(_oldMetaPath).value_or(AssetMeta{});
			_meta.version = ASSET_META_VERSION;
			_meta.guid = _guid;
			_meta.type = _prop.type;
			_meta.sourceExtension = _prop.sourceExtension;
			_meta.files = _prop.extensionsVec;
			AssetMetaIO::Write(_newMetaPath, _meta);

			if (RemoveOldMeta(_oldMetaPath, _newMetaPath))
			{
				ENGINE_LOG("[AssetDatabase] 元ファイルが変わったのでメタファイルの名前を合わせました : %s", _newMetaPath.string().c_str());
			}

			// 本体と種別ごとの一覧を両方そろえる
			UpsertPropertyInternal(_prop);

			_it = m_changedAssetPropMap.erase(_it);
		}

		return _isWaiting;
	}

	void AssetDatabase::ApplyAddedGroups()
	{
		for (auto& [_type, _groupVec] : m_typeAssetGroupTemp)
		{
			// グループごとにメタファイルを作成していく
			for (auto& _group : _groupVec)
			{
				//------------------------------------------------------------------
				// 横に置いてあるメタファイルを探す(持ち込んだファイルの GUID を残すため)
				//
				// 今の形(元ファイルの名前)が無ければ、古い形(拡張子なしの名前)も見る。
				// 種別が違うものは別のアセットなので使わない
				//------------------------------------------------------------------
				std::filesystem::path _foundMetaPath = AssetMetaIO::MakeMetaPath(
					_group.basePath, AssetMetaIO::ChooseSourceExtension(_group.type, _group.extensions));

				auto _found = AssetMetaIO::Read(_foundMetaPath);
				if (!_found || !_found->guid.IsValid() || _found->type != _group.type)
				{
					_foundMetaPath = AssetMetaIO::MakeMetaPath(_group.basePath, "");
					_found = AssetMetaIO::Read(_foundMetaPath);
					if (!_found || !_found->guid.IsValid() || _found->type != _group.type || _found->version >= ASSET_META_VERSION)
					{
						_found = std::nullopt;
						_foundMetaPath.clear();
					}
				}

				AssetMeta _meta = _found.value_or(AssetMeta{});
				if (!_meta.guid.IsValid()) _meta.guid.Create();

				//------------------------------------------------------------------
				// 拡張子の並び : 書いてあるもののうち実体があるものを土台にして、今回の分を足す
				//
				// アセットのフォルダを丸ごと持ち込むと .assetmeta も付いてくる。
				// 通知で拾えるのは今回届いた分だけなので、元から書いてあるものを残す。
				// ただし実体が無いものは引き継がない(存在しないパスを掴んで読み込みに失敗する)
				//------------------------------------------------------------------
				std::vector<std::string> _extensionsVec = FilterExisting(_group.basePath, _group.type, _meta.files);
				for (const auto& _ext : _group.extensions)
				{
					if (std::find(_extensionsVec.begin(), _extensionsVec.end(), _ext) != _extensionsVec.end()) continue;
					_extensionsVec.push_back(_ext);
				}

				_meta.version = ASSET_META_VERSION;
				_meta.type = _group.type;
				_meta.files = _extensionsVec;
				_meta.sourceExtension = AssetMetaIO::ChooseSourceExtension(_group.type, _extensionsVec);

				const std::filesystem::path _metaPath = AssetMetaIO::MakeMetaPath(_group.basePath, _meta.sourceExtension);
				AssetMetaIO::Write(_metaPath, _meta);
				RemoveOldMeta(_foundMetaPath, _metaPath);

				// -----------------------------------------------------
				// ランタイムデータの作成と更新
				// -----------------------------------------------------
				AssetProperty _prop;
				_prop.filePath = _group.basePath;
				_prop.fileName = _group.fileName;
				_prop.type = _group.type;
				_prop.guid = _meta.guid;
				_prop.sourceExtension = _meta.sourceExtension;
				_prop.extensionsVec = _extensionsVec;

				UpsertPropertyInternal(_prop);
			}
		}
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

			// ベースパスと元ファイルの拡張子は名前から読む(古い形なら名前全体がベースパス)
			const auto _name = AssetMetaIO::ParseMetaPath(_entry.path(), _meta->version);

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

	void AssetDatabase::FileWatch()
	{
		//----------------------------------------------------------------------
		// 届いた通知をそのままキューへ積むだけ。
		// どのアセットのものかを調べるのは Update(メインスレッド)の仕事で、
		// ここからデータベースの本体や保留には触らない
		//----------------------------------------------------------------------
		while (m_isWatching)
		{
			// ディレクトリ以下の更新を調べる
			DWORD _bytesReturned = 0;

			if (!ReadDirectoryChangesW(
				m_dirHandle,							// 監視するディレクトリのハンドル
				m_buffer.data(),						// 通知を書き込むバッファ
				static_cast<DWORD>(m_buffer.size()),	// バッファサイズ
				TRUE,									// サブディレクトリも監視
				FILE_NOTIFY_CHANGE_FILE_NAME |			// 作成・削除・名前変更
				FILE_NOTIFY_CHANGE_DIR_NAME |			// フォルダの作成・削除・名前変更
				FILE_NOTIFY_CHANGE_LAST_WRITE |			// ファイル変更
				FILE_NOTIFY_CHANGE_SIZE,				// サイズ変更
				&_bytesReturned,						// 実際に書き込まれたサイズ
				nullptr,								// 同期処理なのでnullptr
				nullptr									// 非同期完了ルーチンを行わない
			))
			{
				if (!m_isWatching) break;
				ENGINE_ERRLOG(false, "[AssetDatabase] ディレクトリ変更監視に失敗");
				break;
			}

			if (!m_isWatching) break;

			//------------------------------------------------------------------
			// 通知があふれた
			//
			// 一度に届く変更がバッファに入りきらないと、0 バイトで返ってくる。
			// このときバッファの中身は前回のままなので、読まずに全体を読み直してもらう
			//------------------------------------------------------------------
			if (_bytesReturned == 0)
			{
				AssetWatchEvent _event = {};
				_event.action = AssetWatchEvent::EAction::Rescan;
				PushWatchEvent(std::move(_event));
				continue;
			}

			// 変更内容を取得
			auto* _info = reinterpret_cast<FILE_NOTIFY_INFORMATION*>(m_buffer.data());

			while (true)
			{
				// ファイルパス : UTF-16 -> std::wstring
				std::filesystem::path _fileName(_info->FileName, _info->FileName + _info->FileNameLength / sizeof(wchar_t));
				std::filesystem::path _filePath = m_assetsFilePath / _fileName;			// Assetを含めたパスになる

				AssetWatchEvent _event = {};
				bool _isPush = true;

				// 変更内容
				switch (_info->Action)
				{
				case FILE_ACTION_ADDED:
					_event.action = AssetWatchEvent::EAction::Added;
					_event.path = _filePath;
					break;

				case FILE_ACTION_REMOVED:
					_event.action = AssetWatchEvent::EAction::Removed;
					_event.path = _filePath;
					break;

				case FILE_ACTION_RENAMED_OLD_NAME:
					// 名前変更前 : 次に届く新しい名前と対にする
					m_renameOldPath = _filePath;
					_isPush = false;
					break;

				case FILE_ACTION_RENAMED_NEW_NAME:
					// 名前変更後。対になる前の名前が無い(監視の外から入ってきた)なら追加と同じ
					_event.action = m_renameOldPath.empty() ? AssetWatchEvent::EAction::Added : AssetWatchEvent::EAction::Renamed;
					_event.path = _filePath;
					_event.oldPath = m_renameOldPath;
					m_renameOldPath.clear();
					break;

				default:
					// 変更 : GUIDとファイルの位置だけを見ているので、内容が変わっても処理しない
					_isPush = false;
					break;
				}

				if (_isPush) PushWatchEvent(std::move(_event));

				// 次がなければ抜ける
				if (_info->NextEntryOffset == 0) break;

				// 次の通知へオフセット分進める
				_info = reinterpret_cast<FILE_NOTIFY_INFORMATION*>(reinterpret_cast<std::byte*>(_info) + _info->NextEntryOffset);
			}
		}
	}

	void AssetDatabase::PushWatchEvent(AssetWatchEvent&& a_event)
	{
		std::lock_guard _lock(m_eventMutex);
		m_eventQueue.push_back(std::move(a_event));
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
	void AssetDatabase::AddFileProperty(const std::filesystem::path& a_filePath)
	{
		auto _assetType = GetAssetType(a_filePath);			// アセットタイプを取得
		if (_assetType == EAssetType::Unknown)
		{
			// 扱えないファイルなので処理を飛ばす
			return;
		}

		ENGINE_LOG(
			"[Resource] ファイルの新規追加を検出しました。Type : %s, Path : %s", GetAssetTypeName(_assetType), a_filePath.string().c_str()
		);

		// 入力されたパスから拡張子を取り除き、ベースパスとして正規化する
		const std::string _normBasePath = MakeBasePath(a_filePath);
		const std::string _fileExt = a_filePath.extension().string();

		//--------------------------------------------------------------------------
		// まだメインスレッドへ渡していない変更を先に見る
		//
		// 1回の通知で同じアセットの拡張子が並んで届く(.gltf と .obmdl をまとめて
		// 置いたときなど)。ここより先に m_assetMap から作り直してしまうと、
		// 直前に積んだ拡張子が毎回上書きで消える。
		// 消すのを待っている(拡張子が空の)アセットも、ここで拡張子が戻って残る
		//--------------------------------------------------------------------------
		for (auto& [_guid, _pendingProp] : m_changedAssetPropMap)
		{
			// 登録されているベースパス、アセットタイプと比較
			if (_pendingProp.filePath != _normBasePath) continue;
			if (_pendingProp.type != _assetType) continue;

			// 同じ拡張子が二重に届くことがあるので重複は積まない
			auto& _extVec = _pendingProp.extensionsVec;
			if (std::find(_extVec.begin(), _extVec.end(), _fileExt) == _extVec.end())
			{
				_extVec.push_back(_fileExt);
			}
			return;
		}

		// 既存のものと同じグループがあればそこに所属する
		for (const auto& [_guid, _assetProp] : m_assetMap)
		{
			// 名前を変える途中のものは、古いパスで拾い直さない
			if (IsMovePending(_guid)) continue;

			// 登録されているベースパス、アセットタイプと比較
			if (_assetProp.filePath != _normBasePath) continue;
			if (_assetProp.type != _assetType) continue;

			// 既存のプロパティを変更して、保存
			AssetProperty _newProp = _assetProp;
			auto& _extVec = _newProp.extensionsVec;
			if (std::find(_extVec.begin(), _extVec.end(), _fileExt) == _extVec.end())
			{
				_extVec.push_back(_fileExt);
			}
			m_changedAssetPropMap[_guid] = _newProp;
			return;
		}

		// 追加待ちのグループに同じベースパスがあればそこへ足す
		// (作りかけのグループを見ないと、同じアセットのグループが拡張子の数だけ出来る)
		auto& _groupVec = m_typeAssetGroupTemp[_assetType];
		for (auto& _group : _groupVec)
		{
			if (_group.basePath != _normBasePath) continue;

			if (std::find(_group.extensions.begin(), _group.extensions.end(), _fileExt)
				== _group.extensions.end())
			{
				_group.extensions.push_back(_fileExt);
			}
			return;
		}

		// なければ新規作成
		AssetGroup _group = {};
		_group.fileName = a_filePath.stem().string();
		_group.basePath = _normBasePath;
		_group.type = _assetType;
		_group.extensions.push_back(_fileExt);
		_groupVec.push_back(_group);
	}
	void AssetDatabase::RemoveFileProperty(const std::filesystem::path & a_filePath)
	{
		auto _assetType = GetAssetType(a_filePath);			// アセットタイプを取得
		if (_assetType == EAssetType::Unknown)
		{
			// 扱えないファイルなので処理を飛ばす
			return;
		}

		ENGINE_LOG(
			"[Resource] ファイルの削除を検出しました。Type : %s, Path : %s", GetAssetTypeName(_assetType), a_filePath.string().c_str()
		);

		// 入力されたパスから拡張子を取り除き、ベースパスとして正規化する
		const std::string _normBasePath = MakeBasePath(a_filePath);
		const std::string _fileExt = a_filePath.extension().string();

		//--------------------------------------------------------------------------
		// まだメインスレッドへ渡していない変更を先に見る
		//
		// .gltf と .obmdl をまとめて消すと通知が2件並んで届く。
		// ここより先に m_assetMap から作り直すと1件目で消した拡張子が戻ってしまい、
		// 配列がいつまでも空にならない = メタファイルが消えないままになる
		//--------------------------------------------------------------------------
		for (auto& [_guid, _pendingProp] : m_changedAssetPropMap)
		{
			// 登録されているベースパス、アセットタイプと比較
			if (_pendingProp.filePath != _normBasePath) continue;
			if (_pendingProp.type != _assetType) continue;

			std::erase(_pendingProp.extensionsVec, _fileExt);
			return;
		}

		// 既存のものと同じグループがあればそこから取り除く
		for (const auto& [_guid, _assetProp] : m_assetMap)
		{
			// 名前を変える途中のものは、古いパスで拾い直さない
			if (IsMovePending(_guid)) continue;

			// 登録されているベースパス、アセットタイプと比較
			if (_assetProp.filePath != _normBasePath) continue;
			if (_assetProp.type != _assetType) continue;

			// 変更用のプロパティ
			AssetProperty _newProp = _assetProp;

			// 配列上に今回のがあれば取り除く
			std::erase(_newProp.extensionsVec, _fileExt);

			// 変更されたデータのみ入れて削除はメインスレッド側で一括で行う
			m_changedAssetPropMap[_guid] = _newProp;
			return;
		}

		//--------------------------------------------------------------------------
		// 追加待ちのグループから取り除く
		//
		// 置いてすぐ消した場合、まだ m_assetMap には入っていない。
		// ここで抜かないと、消えたファイルのメタファイルを Update が作ってしまう
		//--------------------------------------------------------------------------
		auto _groupIt = m_typeAssetGroupTemp.find(_assetType);
		if (_groupIt == m_typeAssetGroupTemp.end()) return;

		auto& _groupVec = _groupIt->second;
		for (auto& _group : _groupVec)
		{
			if (_group.basePath != _normBasePath) continue;

			std::erase(_group.extensions, _fileExt);
			break;
		}

		// 拡張子が全部無くなったグループは作らない
		std::erase_if(_groupVec, [](const AssetGroup& a_group) { return a_group.extensions.empty(); });
	}
	void AssetDatabase::RenameFileProperty(const std::filesystem::path& a_oldPath, const std::filesystem::path& a_newPath)
	{
		// フォルダの名前変更・移動は中身の通知が来ないので、全体を読み直す
		// (中のメタファイルはフォルダと一緒に動いているので GUID は残る)
		std::error_code _ec;
		if (std::filesystem::is_directory(a_newPath, _ec))
		{
			RequestRescan("フォルダの名前が変わりました");
			return;
		}

		// 1ファイルだけのアセットは、メタファイルごと動かして GUID を引き継ぐ
		if (TryQueueMove(a_oldPath, a_newPath)) return;

		//--------------------------------------------------------------------------
		// 引き継げないときは「古い名前を消して、新しい名前を足す」
		//
		// 拡張子が複数あるアセット(.gltf と .obmdl など)の1つだけ名前を変えると、
		// 残りは古い名前のまま。新しい名前は別のアセットになるので、GUID は変わる
		//--------------------------------------------------------------------------
		// 扱えない名前への変更(保存のときの退避名 .bak など)は削除と同じ。
		// すぐ戻ってくれば ApplyChangedAssets の待ち時間で GUID が残るので、知らせない
		const std::string _oldBasePath = MakeBasePath(a_oldPath);
		const bool _isKnownAsset = std::any_of(m_assetMap.begin(), m_assetMap.end(),
			[&_oldBasePath](const auto& a_pair) { return a_pair.second.filePath == _oldBasePath; });
		if (_isKnownAsset && IsSupported(a_oldPath) && IsSupported(a_newPath))
		{
			ENGINE_WARNING(
				"[AssetDatabase] 名前を変えたファイルを別のアセットとして登録し直します(GUID は引き継がれません) : %s -> %s",
				a_oldPath.string().c_str(), a_newPath.string().c_str());
		}

		RemoveFileProperty(a_oldPath);
		AddFileProperty(a_newPath);
	}
	bool AssetDatabase::TryQueueMove(const std::filesystem::path& a_oldPath, const std::filesystem::path& a_newPath)
	{
		// 種別も拡張子も同じで、名前(と置き場)だけが変わったときに限る
		const EAssetType _type = GetAssetType(a_oldPath);
		if (_type == EAssetType::Unknown) return false;
		if (_type != GetAssetType(a_newPath)) return false;

		const std::string _ext = a_oldPath.extension().string();
		if (_ext != a_newPath.extension().string()) return false;

		const std::string _oldBasePath = MakeBasePath(a_oldPath);
		const std::string _newBasePath = MakeBasePath(a_newPath);
		const std::string _newBaseLower = ToLowerPath(_newBasePath);

		// 動かすアセット : 反映済みで、ほかの変更を待っていないもの
		const AssetProperty* _pProp = nullptr;
		for (const auto& [_guid, _prop] : m_assetMap)
		{
			if (_prop.filePath != _oldBasePath || _prop.type != _type) continue;
			_pProp = &_prop;
			break;
		}
		if (!_pProp) return false;
		if (m_changedAssetPropMap.contains(_pProp->guid)) return false;
		if (IsMovePending(_pProp->guid)) return false;

		// 拡張子がこの1つだけのアセットでないと、残りのファイルが古い名前に取り残される
		if (_pProp->extensionsVec.size() != 1 || _pProp->extensionsVec.front() != _ext) return false;

		// 移し先がもう埋まっていないこと(大文字小文字だけの変更は自分自身なので除く)
		const bool _isCaseOnly = ToLowerPath(_oldBasePath) == _newBaseLower;
		if (!_isCaseOnly)
		{
			for (const auto& [_guid, _prop] : m_assetMap)
			{
				if (ToLowerPath(_prop.filePath) == _newBaseLower) return false;
			}
			for (const auto& [_groupType, _groupVec] : m_typeAssetGroupTemp)
			{
				for (const auto& _group : _groupVec)
				{
					if (ToLowerPath(_group.basePath) == _newBaseLower) return false;
				}
			}
			for (const auto& _move : m_movedAssetVec)
			{
				if (ToLowerPath(_move.newBasePath) == _newBaseLower) return false;
			}

			std::error_code _ec;
			if (std::filesystem::exists(AssetMetaIO::MakeMetaPath(_newBasePath, _ext), _ec)) return false;
		}

		AssetMove _move = {};
		_move.guid = _pProp->guid;
		_move.newBasePath = _newBasePath;
		_move.newFileName = a_newPath.stem().string();
		m_movedAssetVec.push_back(_move);
		return true;
	}
	bool AssetDatabase::IsMovePending(const Core::GUID& a_guid) const
	{
		return std::any_of(m_movedAssetVec.begin(), m_movedAssetVec.end(),
			[&a_guid](const AssetMove& a_move) { return a_move.guid == a_guid; });
	}
	bool AssetDatabase::IsKnownDirectory(const std::filesystem::path& a_path) const
	{
		const std::string _dirLower = ToLowerPath(a_path.lexically_normal().generic_string()) + "/";

		for (const auto& [_guid, _prop] : m_assetMap)
		{
			if (ToLowerPath(_prop.filePath).starts_with(_dirLower)) return true;
		}
		return false;
	}
	void AssetDatabase::RequestRescan(const char* a_reason)
	{
		if (!m_isRescanRequested)
		{
			ENGINE_LOG("[AssetDatabase] 全体を読み直します : %s", a_reason);
		}
		m_isRescanRequested = true;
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
