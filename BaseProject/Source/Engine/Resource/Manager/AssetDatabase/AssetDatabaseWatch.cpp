#include "AssetDatabase.h"

// メタファイルの読み書きと名前の決まりは AssetMetaIO が持つ
#include "AssetMetaIO.h"
#include "AssetDatabaseInternal.h"

//==========================================================================================
// AssetDatabase の監視 : ファイルの追加・変更・削除・名前変更・移動を見張り、メインスレッドで取り込む
//==========================================================================================
namespace Engine::Resource
{
	using namespace AssetDatabaseInternal;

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
				// 種別が違うものは別のアセットなので使わない
				//------------------------------------------------------------------
				std::filesystem::path _foundMetaPath = AssetMetaIO::MakeMetaPath(
					_group.basePath, AssetMetaIO::ChooseSourceExtension(_group.type, _group.extensions));

				auto _found = AssetMetaIO::Read(_foundMetaPath);
				if (!_found || !_found->guid.IsValid() || _found->type != _group.type)
				{
					_found = std::nullopt;
					_foundMetaPath.clear();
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
}
