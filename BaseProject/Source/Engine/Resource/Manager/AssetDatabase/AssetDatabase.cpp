#include "AssetDatabase.h"

// メタファイルを組み立てるのでここでは JSON の実体を触る。
// プリコンパイル済みヘッダーへ置くと全翻訳単位に広がるため
#pragma warning(push, 0)
#include <nlohmannJSON/json.hpp>
#pragma warning(pop)

#include "Core/JSONHelper/JSONHelper.h"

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
		/// メタファイルを読む。無い・壊れているときは空のまま返す
		/// </summary>
		/// <param name="a_metaPath">メタファイルのパス</param>
		/// <returns>読めた JSON(読めなければ空)</returns>
		nlohmann::json ReadMetaFile(const std::filesystem::path& a_metaPath)
		{
			nlohmann::json _json;
			if (!std::filesystem::exists(a_metaPath)) return _json;

			std::ifstream _ifs(a_metaPath.string());
			if (!_ifs.is_open()) return _json;

			try
			{
				_ifs >> _json;
			}
			catch (const nlohmann::json::parse_error&)
			{
				ENGINE_WARNING("[AssetDatabase] メタファイルを読めませんでした : %s", a_metaPath.string().c_str());
				_json = nlohmann::json();
			}
			return _json;
		}

		/// <summary>
		/// メタファイルを書く
		/// </summary>
		/// <param name="a_metaPath">メタファイルのパス</param>
		/// <param name="a_json">書く中身</param>
		void WriteMetaFile(const std::filesystem::path& a_metaPath, const nlohmann::json& a_json)
		{
			std::ofstream _metafile(a_metaPath);
			_metafile << a_json.dump(4);
		}

		/// <summary>
		/// 拡張子の並びを JSON の配列にする
		/// </summary>
		/// <param name="a_extensions">拡張子の並び</param>
		/// <returns>JSON の配列</returns>
		nlohmann::json ToJsonArray(const std::vector<std::string>& a_extensions)
		{
			auto _array = nlohmann::json::array();
			for (const auto& _ext : a_extensions) _array.push_back(_ext);
			return _array;
		}
	}

	void AssetDatabase::Init(
		const std::string& a_assetFilePath,
		const std::string& a_metafileExtension,
		bool a_isWatch
	)
	{
		// 初期化
		m_assetsFilePath = a_assetFilePath;
		m_metafileExtension = a_metafileExtension;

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
	void AssetDatabase::AddSupporedExtensions(const TypeExtension& a_data)
	{
		std::unique_lock _gard(m_mutex);
		m_assetTypeExtensionsMap[a_data.type] = a_data;
	}
	Core::GUID AssetDatabase::AddMetaData(const std::string& a_baseFilePath, const std::string& a_type)
	{
		std::unique_lock _gard(m_mutex);
		// 拡張子なしの論理パス
		std::filesystem::path _basePath(a_baseFilePath);				// ファイルパス
		std::filesystem::create_directories(_basePath.parent_path());	// 親フォルダを作成

		// メタファイルパス作成
		std::filesystem::path _metaPath = _basePath.string() + m_metafileExtension;

		// メタファイルの作成（すでに存在していれば既存のGUIDを使う）
		nlohmann::json _json = ReadMetaFile(_metaPath);
		Core::GUID _guid;

		if (!_json.is_null())
		{
			// 既存のメタファイルがあればそこから取得
			_guid.FromString(Core::JSONHelper::GetValue<std::string>("GUID", _json, Core::DEFAULT_GUID.String()));
		}

		// GUIDが引けないメタファイル(無い・壊れている)なら作り直す
		if (!_guid.IsValid())
		{
			_guid.Create();
			_json = nlohmann::json();
			_json["GUID"] = _guid.String();
			_json["Type"] = a_type;
			_json["Files"] = nlohmann::json::array();		// 手動追加時には空配列

			WriteMetaFile(_metaPath, _json);
		}

		// -----------------------------------------------------
		// ランタイムデータの作成と更新
		// -----------------------------------------------------
		AssetProperty _prop;
		_prop.filePath = _basePath.lexically_normal().generic_string();
		_prop.fileName = _basePath.filename().string();
		// JSONからTypeを取得（なければ引数のa_type）
		_prop.type = Core::JSONHelper::GetValue<std::string>("Type", _json, a_type);
		_prop.guid = _guid;

		// アセットが持っている拡張子リストの復元（CreateRuntimeDataと同じ動き）
		if (_json.contains("Files"))
		{
			for (const auto& _ext : _json["Files"])
			{
				_prop.extensionsVec.push_back(_ext.get<std::string>());
			}
		}

		// GUIDをキーにして登録（上書き更新）
		UpsertPropertyInternal(_prop);

		// -----------------------------------------------------
		// ツリー階層構造の再構築
		// -----------------------------------------------------
		RefreshAssetTree();

		return _prop.guid;
	}
	bool AssetDatabase::IsValid(const Core::GUID& a_guid) const
	{
		std::shared_lock _gard(m_mutex);
		return m_assetMap.contains(a_guid);
	}
	void AssetDatabase::CreateMetaFileForAllAssets()
	{
		std::unique_lock _gard(m_mutex);
		CreateMetaFileForAllAssetsInternal();
	}
	void AssetDatabase::CreateMetaFileForAllAssetsInternal()
	{
		//----------------------------------------------------------------------
		// 拡張子なしのベースパスごとに拡張子をまとめる
		//----------------------------------------------------------------------
		// キーは小文字化したベースパス。Windowsのファイルシステムは大文字小文字を
		// 区別しないので、"Sand.gltf" と "sand.png" は別のグループになるのに、
		// 書き出す .assetmeta は同じ1つのファイルを指してしまう。
		// 分けたままにすると、後から書いたグループが先のグループの拡張子リストを
		// 丸ごと上書きする(GUIDとTypeだけは既存ファイルから引き継がれるので、
		// 「Typeは Model なのに Files は .png だけ」という状態が出来上がり、
		// モデルとして読もうとしたときに拡張子が見つからず読み込みに失敗する)。
		//
		// 実際に使うベースパスの綴りは、最初に見つけたものを採用する。
		//----------------------------------------------------------------------

		std::map<std::string, AssetGroup> _assetGroups;

		// スキャンしてベース名ごとに拡張子をグループ化
		for (const std::filesystem::directory_entry& _entry : std::filesystem::recursive_directory_iterator(m_assetsFilePath))
		{
			// エントリーがファイルかつサポートされた拡張子なら
			if (_entry.is_regular_file() && IsSupported(_entry.path()))
			{
				const std::string _basePathStr = MakeBasePath(_entry.path());				// 拡張子なしのベースパス

				// ベースパスのグループに追加(ファイルシステムに合わせて大文字小文字を無視する)
				AssetGroup& _group = _assetGroups[ToLowerPath(_basePathStr)];
				if (_group.basePath.empty()) _group.basePath = _basePathStr;

				_group.extensions.push_back(_entry.path().extension().string());
			}
		}

		// 全ファイルがグループに登録されたため、グループごとのメタファイルを作成
		for (const auto& [_key, _group] : _assetGroups)
		{
			const std::string&              _basePathStr = _group.basePath;
			const std::vector<std::string>& _extensions  = _group.extensions;

			//------------------------------------------------------------------
			// 種別のまたがりを知らせる
			//------------------------------------------------------------------
			// このデータベースは「拡張子を除いたパス」でアセットを1件と数えるので、
			// 同じフォルダの同じ名前に別種のファイルを置くと1件にまとめられてしまう
			// (例 : Sand.gltf と sand.png)。まとめられた側は個別のアセットとして
			// 引けなくなり、モデルのテクスチャが解決できないといった形で出る。
			// 直し方は「片方の名前を変える」しかないので、気づけるように出しておく。
			//------------------------------------------------------------------
			{
				std::string _firstType = "";
				for (const auto& _ext : _extensions)
				{
					const std::string _type = GetAssetType(_ext);
					if (_type.empty()) continue;

					if (_firstType.empty()) { _firstType = _type; continue; }
					if (_firstType == _type) continue;

					ENGINE_WARNING(
						"[AssetDatabase] 同じ名前に別種のアセットがあります(片方の名前を変えてください) : %s (%s / %s)",
						_basePathStr.c_str(), _firstType.c_str(), _type.c_str());
					break;
				}
			}

			// 作成するメタファイルのフルパスを作成
			std::filesystem::path _metafilePath = _basePathStr + m_metafileExtension;

			// すでにメタファイルが存在する場合は、持っている拡張子リストのみ更新して保存
			nlohmann::json _json = ReadMetaFile(_metafilePath);
			const nlohmann::json _original = _json;
			if (_json.is_null())
			{
				Core::GUID _guid;
				_guid.Create();
				_json["GUID"] = _guid.String();

				// 拡張子からタイプを推測する。
				// 最初に見つかった拡張子のタイプで確定させる(=先に並んでいるものが優先)。
				// 種別ごとのループを抜けずに回し続けると、後ろの種別に一致したときに
				// 上書きされ、同じ構成でも並び順しだいで別のタイプになってしまう。
				std::string _typeStr = "Unknown";
				for (const auto& _ext : _extensions)
				{
					const std::string _type = GetAssetType(_ext);
					if (_type.empty()) continue;

					_typeStr = _type;
					break;
				}
				_json["Type"] = _typeStr;
			}

			// 拡張子リストを常に最新の状態に更新。
			// 中身が変わらないなら書かない(起動時と読み直しのたびに全部を書き直さない)
			_json["Files"] = ToJsonArray(_extensions);
			if (_json != _original) WriteMetaFile(_metafilePath, _json);
		}
	}

	void AssetDatabase::Update()
	{
		std::unique_lock _gard(m_mutex);

		// 変更が検知されていればランタイムデータを書き換える : メインスレッド
		if (!m_isDirtyDir) return;
		m_isDirtyDir = false;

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
				m_isDirtyDir = true;
				return;
			}

			ENGINE_LOG("[AssetDatabase] アセットフォルダを読み直しました(%zu 件)", m_assetMap.size());
			return;
		}

		// 名前の変更 → 既存の増減 → 新規、の順。
		// 先に名前を変えておかないと、移し先のパスで届いた変更を拾えない
		ApplyMovedAssets();
		const bool _isWaiting = ApplyChangedAssets();
		ApplyAddedGroups();

		// -----------------------------------------------------
		// ツリー階層構造の再構築
		// -----------------------------------------------------
		RefreshAssetTree();

		m_typeAssetGroupTemp.clear();

		// 消すのを待っているものがあれば、次のフレームもここを通す
		if (_isWaiting) m_isDirtyDir = true;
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
			// 動かした通知も届くが、.assetmeta は登録タイプに無いので無視される
			//----------------------------------------------------------------------
			const std::filesystem::path _oldMeta = _prop.filePath + m_metafileExtension;
			const std::filesystem::path _newMeta = _move.newBasePath + m_metafileExtension;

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
			const AssetProperty& _prop = _it->second;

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
				std::filesystem::remove(_prop.filePath + m_metafileExtension, _ec);

				ErasePropertyInternal(_guid);
				_it = m_changedAssetPropMap.erase(_it);
				continue;
			}
			m_emptiedTimeMap.erase(_guid);

			// 本体と種別ごとの一覧を両方そろえる
			UpsertPropertyInternal(_prop);

			// メタファイルの拡張子リストを最新にする(GUID と Type は書いてあるものを残す)
			const std::filesystem::path _metaPath = _prop.filePath + m_metafileExtension;
			nlohmann::json _json = ReadMetaFile(_metaPath);
			if (_json.is_null())
			{
				_json["GUID"] = _guid.String();
				_json["Type"] = _prop.type;
			}
			_json["Files"] = ToJsonArray(_prop.extensionsVec);
			WriteMetaFile(_metaPath, _json);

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
				// 作成するメタファイルのフルパスを作成
				std::filesystem::path _metaPath = _group.basePath + m_metafileExtension;

				// メタファイルの作成（すでに存在していれば既存のGUIDを使う）
				nlohmann::json _json = ReadMetaFile(_metaPath);
				Core::GUID _guid;

				// 拡張子リスト : メタファイルへ書くものと登録するもので同じものを使う
				std::vector<std::string> _extensionsVec = {};

				// 念のため既存のメタファイルがないかチェック
				if (!_json.is_null())
				{
					// 既存のメタファイルがあればそこから取得
					_guid.FromString(Core::JSONHelper::GetValue<std::string>("GUID", _json, Core::DEFAULT_GUID.String()));

					//--------------------------------------------------------------
					// 書いてある拡張子リストを土台にする
					//
					// アセットのフォルダを丸ごと持ち込むと .assetmeta も付いてくる。
					// 通知で拾えるのは今回届いた分だけなので、
					// 元から書いてあるものを残したうえで今回の分を足す。
					//
					// ただし実体が無いものは引き継がない。
					// GetFilePathFromGUID は .ob/.oj を優先して返すため、
					// 消えた独自データが載ったままだと存在しないパスを掴んで
					// 読み込みに失敗する(足りない分は後から届く通知で戻る)
					//--------------------------------------------------------------
					if (_json.contains("Files"))
					{
						for (const auto& _extJson : _json["Files"])
						{
							auto _ext = _extJson.get<std::string>();
							if (!std::filesystem::exists(_group.basePath + _ext)) continue;

							_extensionsVec.push_back(_ext);
						}
					}
				}

				// GUIDが引けないメタファイル(壊れている・手で作られた)なら発行し直す
				if (!_guid.IsValid())
				{
					_guid.Create();
				}
				_json["GUID"] = _guid.String();

				// タイプは書いてあるものを優先する(持ち込んだメタファイルの種別を勝手に変えない)
				if (!_json.contains("Type")) _json["Type"] = _type;

				// 今回検出した拡張子を足す(すでに載っているものは足さない)
				for (const auto& _ext : _group.extensions)
				{
					if (std::find(_extensionsVec.begin(), _extensionsVec.end(), _ext) != _extensionsVec.end()) continue;

					_extensionsVec.push_back(_ext);
				}

				//------------------------------------------------------------------
				// メタファイルへ書き戻す
				//
				// 既存のメタファイルがあった場合も必ず通すこと。
				// 新規作成のときだけ書いていると Files が古いまま残り、
				// ディスクの内容とランタイムデータが食い違う
				//------------------------------------------------------------------
				_json["Files"] = ToJsonArray(_extensionsVec);
				WriteMetaFile(_metaPath, _json);

				// -----------------------------------------------------
				// ランタイムデータの作成と更新
				// -----------------------------------------------------
				AssetProperty _prop;
				_prop.filePath = _group.basePath;
				_prop.fileName = _group.fileName;
				// タイプは今書き出したメタファイルに合わせる(CreateRuntimeDataと同じ引き方)
				_prop.type = Core::JSONHelper::GetValue<std::string>("Type", _json, _group.type);
				_prop.guid = _guid;
				_prop.extensionsVec = _extensionsVec;

				UpsertPropertyInternal(_prop);
			}
		}
	}

	void AssetDatabase::CreateRuntimeData()
	{
		std::unique_lock _gard(m_mutex);
		CreateRuntimeDataInternal();
	}
	void AssetDatabase::CreateRuntimeDataInternal(bool a_isListSkipped)
	{
		m_assetMap.clear();
		m_typeMetaMap.clear();

		size_t _skippedCount = 0;	// 実体の無いメタファイルの数

		// 指定フォルダ以下のメタファイルをすべて検索
		for (auto& _entry : std::filesystem::recursive_directory_iterator(m_assetsFilePath))
		{
			// 通常ファイルでない ・ メタファイルではない
			if (_entry.is_regular_file() == false) continue;
			if (_entry.path().extension().string() != m_metafileExtension) continue;

			// メタファイルの読み込み
			nlohmann::json _json = ReadMetaFile(_entry.path());
			if (_json.is_null()) continue;

			// 現在のリソースパス（メタファイルの拡張子 .assetmeta を削除）
			auto _resPath = _entry.path();
			_resPath.replace_extension("");

			// アセットプロパティの作成
			AssetProperty _property = {};

			// パスの正規化（ 区切り = / ）
			_property.filePath = _resPath.lexically_normal().generic_string();				// ファイルパス
			_property.fileName = _resPath.filename().string();								// ファイル名
			_property.type = Core::JSONHelper::GetValue<std::string>("Type", _json, "Unknown");	// タイプの取得

			// GUIDの取得
			Core::GUID _guid = {};
			std::string _default = _guid.String();
			_property.guid.FromString(Core::JSONHelper::GetValue<std::string>("GUID", _json, _default));

			//----------------------------------------------------------------------
			// 拡張子リストの復元 : 実体があり、扱える拡張子のものだけ
			//
			// メタファイルだけ残っているアセット(実体を消した・名前を変えた)を
			// 復活させると、存在しないパスを返して読み込みに失敗する。
			// 扱えない拡張子(登録を外した .fbx など)も、読めないので載せない
			//----------------------------------------------------------------------
			if (_json.contains("Files"))
			{
				for (const auto& _extJson : _json["Files"])
				{
					const std::string _ext = _extJson.get<std::string>();
					if (!IsSupported(_ext)) continue;
					if (!std::filesystem::exists(_property.filePath + _ext)) continue;

					_property.extensionsVec.push_back(_ext);
				}
			}

			if (_property.extensionsVec.empty())
			{
				++_skippedCount;
				if (a_isListSkipped)
				{
					ENGINE_WARNING("[AssetDatabase] 実体の無いメタファイルを読み飛ばしました : %s", _entry.path().string().c_str());
				}
				continue;
			}

			// GUIDをキーにして登録
			m_assetMap[_property.guid] = _property;

			// 拡張子ごとにメタ配列を作成
			m_typeMetaMap[_property.type].push_back(_property);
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
		std::shared_lock _gard(m_mutex);
		return GetFilePathFromGUIDInternal(a_guid);
	}

	std::string AssetDatabase::GetFilePathFromGUIDInternal(const Core::GUID& a_guid) const
	{
		const AssetProperty* _pProp = FindPropertyInternal(a_guid);
		if (!_pProp) return "";

		const AssetProperty& _prop = *_pProp;

		// 最適な拡張子を探して結合する (.ob > .oj > 元データの順)
		auto _typeIt = m_assetTypeExtensionsMap.find(_prop.type);
		if (_typeIt != m_assetTypeExtensionsMap.end())
		{
			const auto& _typeData = _typeIt->second;

			// 1. 独自規格 (.ob系, .oj系) があれば優先して返す
			for (const auto& _tExt : _typeData.typeExt)
			{
				for (const auto& _ext : _prop.extensionsVec)
				{
					if (_ext.find(_tExt) == 0) return _prop.filePath + _ext;
				}
			}

			// 2. なければベース拡張子 (.gltf等) を返す
			for (const auto& _ext : _prop.extensionsVec)
			{
				for (const auto& _baseExt : _typeData.extensions)
				{
					if (_ext == _baseExt) return _prop.filePath + _ext;
				}
			}
		}

		// 万が一解決できなかった場合は、持っている最初の拡張子をとりあえず付ける
		if (!_prop.extensionsVec.empty())
		{
			return _prop.filePath + _prop.extensionsVec[0];
		}

		return _prop.filePath; // 最終手段
	}

	std::string AssetDatabase::GetBaseFilePathFromGUID(const Core::GUID& a_guid) const
	{
		std::shared_lock _gard(m_mutex);
		const AssetProperty* _pProp = FindPropertyInternal(a_guid);
		return _pProp ? _pProp->filePath : "";
	}

	std::string AssetDatabase::GetFileNameFromGUID(const Core::GUID& a_guid) const
	{
		std::shared_lock _gard(m_mutex);
		const AssetProperty* _pProp = FindPropertyInternal(a_guid);
		return _pProp ? _pProp->fileName : "";
	}

	std::string AssetDatabase::GetTypeFromGUID(const Core::GUID& a_guid) const
	{
		std::shared_lock _gard(m_mutex);
		const AssetProperty* _pProp = FindPropertyInternal(a_guid);
		return _pProp ? _pProp->type : "";
	}

	Core::GUID AssetDatabase::GetGUIDFromFilePath(const std::string& a_path) const
	{
		std::shared_lock _gard(m_mutex);
		return GetGUIDFromFilePathInternal(a_path);
	}

	Core::GUID AssetDatabase::GetGUIDFromFilePathInternal(const std::string& a_path) const
	{
		// 入力されたパスから拡張子を取り除き、ベースパスとして正規化する
		const std::string _normBasePath = MakeBasePath(a_path);

		for (auto& [_guid, _assetProp] : m_assetMap)
		{
			// 登録されているベースパスと比較
			if (_assetProp.filePath == _normBasePath)
			{
				return _guid;
			}
		}

		return Core::DEFAULT_GUID;
	}

	std::optional<AssetProperty> AssetDatabase::GetAssetPropertyCopy(const Core::GUID& a_guid) const
	{
		std::shared_lock _gard(m_mutex);
		const AssetProperty* _pProp = FindPropertyInternal(a_guid);
		if (!_pProp) return std::nullopt;
		return *_pProp;
	}

	std::optional<AssetProperty> AssetDatabase::GetAssetPropertyCopy(const std::string& a_filePath) const
	{
		std::shared_lock _gard(m_mutex);
		const AssetProperty* _pProp = FindPropertyInternal(GetGUIDFromFilePathInternal(a_filePath));
		if (!_pProp) return std::nullopt;
		return *_pProp;
	}

	const std::unordered_map<std::string, TypeExtension>& AssetDatabase::GetAssetTypeExtensionsMap() const
	{
		return m_assetTypeExtensionsMap;
	}

	std::span<const AssetProperty> AssetDatabase::GetTypeMetaVec(const std::string& a_type) const
	{
		std::shared_lock _gard(m_mutex);
		auto _it = m_typeMetaMap.find(a_type);
		if (_it != m_typeMetaMap.end())
		{
			return _it->second;
		}
		return std::span<const AssetProperty>();
	}

	const AssetProperty* AssetDatabase::GetAssetProperty(const Core::GUID& a_guid) const
	{
		std::shared_lock _gard(m_mutex);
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
		std::shared_lock _gard(m_mutex);
		return FindPropertyInternal(GetGUIDFromFilePathInternal(a_filePath));
	}

	AssetProperty* AssetDatabase::FindAssetProperty(const Core::GUID& a_guid)
	{
		std::shared_lock _gard(m_mutex);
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
			auto _typeIt = m_typeMetaMap.find(_oldIt->second.type);
			if (_typeIt != m_typeMetaMap.end())
			{
				std::erase_if(_typeIt->second, [&a_prop](const AssetProperty& a_p) { return a_p.guid == a_prop.guid; });
			}
		}

		m_assetMap[a_prop.guid] = a_prop;

		auto& _metaVec = m_typeMetaMap[a_prop.type];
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
		auto _typeIt = m_typeMetaMap.find(_it->second.type);
		if (_typeIt != m_typeMetaMap.end())
		{
			std::erase_if(_typeIt->second, [&a_guid](const AssetProperty& a_prop) { return a_prop.guid == a_guid; });
		}

		m_assetMap.erase(_it);
	}

	void AssetDatabase::FileWatch()
	{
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

			{
				std::unique_lock _gard(m_mutex);

				//------------------------------------------------------------------
				// 通知があふれた
				//
				// 一度に届く変更がバッファに入りきらないと、0 バイトで返ってくる。
				// このときバッファの中身は前回のままなので、読まずに全体を読み直す
				//------------------------------------------------------------------
				if (_bytesReturned == 0)
				{
					RequestRescan("変更の通知があふれました");
					continue;
				}

				// 変更内容を取得
				auto* _info = reinterpret_cast<FILE_NOTIFY_INFORMATION*>(m_buffer.data());

				while (true)
				{
					// ファイルパス : UTF-16 -> std::wstring
					std::filesystem::path _fileName(_info->FileName, _info->FileName + _info->FileNameLength / sizeof(wchar_t));
					std::filesystem::path _filePath = m_assetsFilePath / _fileName;			// Assetを含めたパスになる

					// 変更内容
					switch (_info->Action)
					{
					case FILE_ACTION_ADDED:
					{
						//----------------------------------------------------------
						// フォルダを持ち込んだときは中身の通知が来ないことがある。
						// 扱えるファイルが入っているときだけ全体を読み直す
						// (空のフォルダを作っただけなら、後から中身の通知が届く)
						//----------------------------------------------------------
						std::error_code _ec;
						if (std::filesystem::is_directory(_filePath, _ec))
						{
							bool _hasAsset = false;
							for (auto _it = std::filesystem::recursive_directory_iterator(_filePath, _ec);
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

						// 追加
						AddFileProperty(_filePath);
						break;
					}
					case FILE_ACTION_REMOVED:
					{
						// フォルダを消したときは中身の通知が来ない。
						// もう無いので種類は引けないため、アセットを含むフォルダだったかで見分ける
						if (GetAssetType(_filePath).empty() && IsKnownDirectory(_filePath))
						{
							RequestRescan("フォルダが削除されました");
							break;
						}

						// 削除
						RemoveFileProperty(_filePath);
						break;
					}
					case FILE_ACTION_MODIFIED:
					{
						// 変更 : GUIDとファイルの位置だけを見ているので、内容が変わっても処理しない
						break;
					}
					case FILE_ACTION_RENAMED_OLD_NAME:
					{
						// 名前変更前 : 次に届く新しい名前と対にする
						m_renameOldPath = _filePath;
						break;
					}
					case FILE_ACTION_RENAMED_NEW_NAME:
					{
						// 名前変更後
						if (m_renameOldPath.empty())
						{
							// 対になる前の名前が無い(監視の外から入ってきた)なら追加と同じ
							AddFileProperty(_filePath);
						}
						else
						{
							RenameFileProperty(m_renameOldPath, _filePath);
						}
						m_renameOldPath.clear();
						break;
					}
					}


					// 次がなければ抜ける
					if (_info->NextEntryOffset == 0) break;

					// 次の通知へオフセット分進める
					_info = reinterpret_cast<FILE_NOTIFY_INFORMATION*>(reinterpret_cast<std::byte*>(_info) + _info->NextEntryOffset);
				}

				m_isDirtyDir = true;
			}
		}
	}

	bool AssetDatabase::IsSupported(const std::filesystem::path& a_filepath) const
	{
		return !GetAssetType(a_filepath).empty();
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
		if (_assetType.empty())
		{
			//空なら必要のないアセットなので処理を飛ばす
			return;
		}

		ENGINE_LOG(
			"[Resource] ファイルの新規追加を検出しました。Type : %s, Path : %s", _assetType.c_str(), a_filePath.string().c_str()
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
		if (_assetType.empty())
		{
			//空なら必要のないアセットなので処理を飛ばす
			return;
		}

		ENGINE_LOG(
			"[Resource] ファイルの削除を検出しました。Type : %s, Path : %s", _assetType.c_str(), a_filePath.string().c_str()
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
		if (_isKnownAsset && !GetAssetType(a_oldPath).empty() && !GetAssetType(a_newPath).empty())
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
		const std::string _type = GetAssetType(a_oldPath);
		if (_type.empty()) return false;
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
			if (std::filesystem::exists(_newBasePath + m_metafileExtension, _ec)) return false;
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
		m_isDirtyDir = true;
	}
	std::string AssetDatabase::GetAssetType(const std::filesystem::path& a_filePath) const
	{
		// 拡張子だけが渡されたとき(".png")は、それ自体を拡張子として見る。
		// path(".png") はドットで始まるファイル名として扱われ、extension() が空になるため
		std::string _fileExt = a_filePath.extension().string();
		if (_fileExt.empty())
		{
			const std::string _name = a_filePath.filename().string();
			if (!_name.empty() && _name.front() == '.') _fileExt = _name;
		}
		if (_fileExt.empty()) return {};

		// サポートされた拡張子と一致するかチェック
		for (auto& [_type, _typeExt] : m_assetTypeExtensionsMap)
		{
			// ベース拡張子のチェック (.gltf など)
			for (const auto& _ext : _typeExt.extensions)
			{
				if (_fileExt == _ext) return _type;
			}

			// 独自規格のチェック (.ob, .oj)
			for (const auto& _tExt : _typeExt.typeExt)
			{
				if (_fileExt.find(_tExt) == 0) return _type;
			}
		}

		// 見つからなければ空を返す
		return {};
	}
}
