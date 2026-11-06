#pragma once

#include "AssetTypes.h"
namespace Engine::Resource
{
	// アセットグループ : タイプごとに分けるプロパティを作る中間素材
	// 初回にできたものを基準として集める
	struct AssetGroup
	{
		EAssetType					type = EAssetType::Unknown;	// タイプ : 初回のものを入れる
		std::string					basePath = "";		// 拡張子なしのベースパス(実際の綴り)
		std::string					fileName = "";		// ファイル名
		std::vector<std::string>	extensions = {};	// そのベースパスに付いている拡張子
	};

	// 名前を変えたアセットの移し先 : メタファイルごと動かして GUID を引き継ぐ
	struct AssetMove
	{
		Core::GUID	guid = {};					// 動かすアセット
		std::string	newBasePath = "";			// 移し先の拡張子なしのベースパス
		std::string	newFileName = "";			// 移し先のファイル名
	};

	// 監視スレッドが積む通知 1 件 : ファイルシステムから届いたものをそのまま運ぶ
	struct AssetWatchEvent
	{
		enum class EAction : uint8_t
		{
			Added,				// 置かれた(path)
			Removed,			// 消された(path)
			Renamed,			// 名前が変わった(oldPath → path)
			Rescan,				// 個別に追えない(通知があふれた) : 全体を読み直す
		};

		EAction					action = EAction::Added;
		std::filesystem::path	path = {};			// 対象(名前変更なら新しい名前)
		std::filesystem::path	oldPath = {};		// 名前変更の前の名前
	};

	//==========================================================================================
	// 読み取り用の写し
	//
	// 本体(メインスレッドだけが書き換える)を写して作り、作ったあとは書き換えない。
	// 値で返す関数は、これを shared_ptr で受け取ってから読むので、ロック無しで
	// どのスレッドから引いてもよい。本体が変わるたびに新しく作って差し替える
	//==========================================================================================
	struct AssetSnapshot
	{
		std::unordered_map<Core::GUID, AssetProperty>				assetMap = {};		// GUID → アセット
		std::unordered_map<std::string, std::vector<Core::GUID>>	pathIndex = {};		// 小文字のベースパス → GUID(種別違いで複数ありうる)
	};

	//==========================================================================================
	// ゲームに使用する外部アセットを管理する
	//
	// ---- スレッドについて ----
	// ・ディレクトリの監視は別スレッドで回り、届いた通知をキュー(m_eventQueue)へ積むだけ。
	//   通知を読み解いてデータベースへ反映するのは Update()(メインスレッド)だけ。
	// ・本体(m_assetMap / m_typeMetaMap / m_assetRootNode)と保留を書き換えるのはメインスレッドだけ。
	//   Init / CreateMetaFileForAllAssets / CreateRuntimeData / AddMetaData / Update がそれに当たる。
	// ・文字列・GUID・写しを返す関数は、読み取り用の写し(AssetSnapshot)から引くので、
	//   ロック無しでどのスレッドから呼んでもよい(ロード中のワーカーはこちらを使う)。
	//   反映が終わるまでは、前の写しの内容が返る。
	// ・ポインタや参照を返す関数(GetAssetProperty / FindAssetProperty / GetTypeMetaVec /
	//   GetAssetRootNode)はメインスレッド専用。返った先は次の Update で書き換わりうるので、
	//   フレームをまたいで持たないこと。ほかのスレッドから呼ぶと一度だけ警告を出す
	//==========================================================================================
	class AssetDatabase
	{
	public:

		AssetDatabase() = default;
		~AssetDatabase() = default;
		NON_COPYABLE_NON_MOVABLE(AssetDatabase);

		//-----------------------------------------------------------------------------------------------------
		// 初期化
		//-----------------------------------------------------------------------------------------------------

		/// <summary>
		/// アセットの上位フォルダを指定し、必要なら監視スレッドを立てる(メインスレッド)
		/// </summary>
		/// <remarks>呼んだスレッドをメインスレッドとして覚える</remarks>
		/// <param name="a_assetFilePath">アセットが入っているフォルダ</param>
		/// <param name="a_isWatch">起動中のファイルの出し入れを監視するか(しなければ起動時のものだけ)</param>
		void Init(
			const std::string& a_assetFilePath,
			bool a_isWatch = true
		);

		/// <summary>
		/// 監視スレッドを止めてハンドルを閉じる
		/// </summary>
		void Release();

		/// <summary>
		/// アセットフォルダ以下を検索して、すべてのアセットにメタファイルを作る(メインスレッド)
		/// </summary>
		/// <remarks>
		/// メタファイルは元ファイル1つに1つ(Sand.gltf.assetmeta。名前と中身は AssetMetaIO)。
		/// 古い形(Sand.assetmeta)は GUID を保ったまま今の形へ書き直し、古いものは消す
		/// </remarks>
		void CreateMetaFileForAllAssets();

		/// <summary>
		/// メタファイルを読み、ランタイム用の情報へ変換する(メインスレッド)
		/// </summary>
		void CreateRuntimeData();

		//-----------------------------------------------------------------------------------------------------
		// 更新
		//-----------------------------------------------------------------------------------------------------

		/// <summary>
		/// 監視スレッドが積んだ通知を読み解いて反映し、読み取り用の写しを差し替える(メインスレッド)
		/// </summary>
		void Update();

		//-------------------------------------------------------------------------------------------------
		// メタファイルを先回りして作り、GUIDを発行する
		//
		// 普通のアセットの新規作成では呼ばないこと。
		// ファイルを置けば Update() の監視が拾ってメタファイルもGUIDも用意する。
		//
		// ここを通すのは「書き出す中身にGUIDが要る」ものだけ。
		//   ・モデル変換 : サブアセット(マテリアル/メッシュ/アニメ)のGUIDを .mdl 本体へ書く
		//   ・シーン新規作成 : 発行したGUIDでそのまま開く
		// 監視の通知は翌フレームの Update で反映されるので、これらには間に合わない
		//-------------------------------------------------------------------------------------------------

		/// <summary>
		/// メタファイルを先に作って GUID を発行する(メインスレッド)
		/// </summary>
		/// <param name="a_newFilePath">拡張子なしのベースパス</param>
		/// <param name="a_type">アセットの種別</param>
		/// <returns>発行した(またはすでにあった)GUID</returns>
		Core::GUID AddMetaData(const std::string& a_newFilePath, EAssetType a_type);

		// ---- 値で返すアクセサ : 読み取り用の写しから引く。どのスレッドからでもよい ----

		/// <summary>
		/// データベース内に GUID が存在するか
		/// </summary>
		/// <param name="a_guid">調べる GUID</param>
		/// <returns>登録されていれば true</returns>
		bool IsValid(const Core::GUID& a_guid) const;

		std::string GetFilePathFromGUID(const std::string& a_guid) const;		// GUIDから現在のファイルパスを取得
		std::string GetFilePathFromGUID(const Core::GUID& a_guid) const;		// GUIDから現在のファイルパスを取得
		std::string GetBaseFilePathFromGUID(const Core::GUID& a_guid) const;	// ベースファイルパスの取得
		std::string GetFileNameFromGUID(const Core::GUID& a_guid) const;		// ファイルネームの取得
		EAssetType GetTypeFromGUID(const Core::GUID& a_guid) const;			// 種別の取得(見つからなければ Unknown)

		/// <summary>
		/// ファイルパスから GUID を引く
		/// </summary>
		/// <remarks>
		/// 同じ名前に別種のアセットがある(Sand.gltf と sand.png)ときは、
		/// 渡したパスの拡張子の種別で選ぶ。拡張子が無ければ最初に見つかったもの
		/// </remarks>
		/// <param name="a_path">アセットのパス(拡張子は付いていてもいなくてもよい)</param>
		/// <returns>見つからなければ DEFAULT_GUID</returns>
		Core::GUID GetGUIDFromFilePath(const std::string& a_path) const;

		/// <summary>
		/// GUID からメタ情報の写しを引く。見つからなくてもログを出さない
		/// </summary>
		/// <param name="a_guid">引く GUID</param>
		/// <returns>見つからなければ空</returns>
		std::optional<AssetProperty> GetAssetPropertyCopy(const Core::GUID& a_guid) const;

		/// <summary>
		/// ファイルパスからメタ情報の写しを引く(選び方は GetGUIDFromFilePath と同じ)
		/// </summary>
		/// <param name="a_filePath">アセットのパス</param>
		/// <returns>見つからなければ空</returns>
		std::optional<AssetProperty> GetAssetPropertyCopy(const std::string& a_filePath) const;

		// ---- ポインタ・参照で返すアクセサ : メインスレッド専用 ----
		const AssetNode& GetAssetRootNode() const;										// アセット構造取得
		std::span<const AssetProperty> GetTypeMetaVec(EAssetType a_type) const;		// 指定したタイプのメタ配列取得

		const AssetProperty* GetAssetProperty(const Core::GUID& a_guid) const;
		const AssetProperty* GetAssetProperty(const std::string& a_filePath) const;

		/// <summary>
		/// GUIDからメタ情報を引く。見つからなくてもログを出さない(メインスレッド専用)
		/// </summary>
		/// <remarks>
		/// GetAssetProperty は見つからないとログを出すので、エディターのように
		/// 毎フレーム引く場所では使えない(参照が1つ切れているだけでログが埋まる)。
		/// 「引けたら出す・駄目なら出さない」を判断するためのもの。
		/// 返るのは m_assetMap の実体なので、アセットパネルが配っているものと同じポインタ。
		/// </remarks>
		AssetProperty* FindAssetProperty(const Core::GUID& a_guid);
	private:

		//-----------------------------------------------------------------------------------------------------
		// 本体の操作(メインスレッド)
		//-----------------------------------------------------------------------------------------------------

		// アセットフォルダ以下を検索して、すべてのアセットにメタファイルを作る
		void CreateMetaFileForAllAssetsInternal();

		// ランタイム用情報へと変換
		// a_isListSkipped : 実体の無いメタファイルを1件ずつ警告に出すか(false なら数だけ)
		void CreateRuntimeDataInternal(bool a_isListSkipped = true);

		// GUID から実体を引く(無ければ nullptr)
		const AssetProperty* FindPropertyInternal(const Core::GUID& a_guid) const;

		// 本体へ登録・上書きする(種別ごとの一覧も一緒にそろえる)
		void UpsertPropertyInternal(const AssetProperty& a_prop);

		// 本体から取り除く(種別ごとの一覧からも)
		void ErasePropertyInternal(const Core::GUID& a_guid);

		// 本体から読み取り用の写しを作り直して差し替える
		void PublishSnapshot();

		// 今の読み取り用の写し(まだ作られていなければ空の写し)
		std::shared_ptr<const AssetSnapshot> LoadSnapshot() const;

		// メインスレッド専用の関数がほかのスレッドから呼ばれていないか(呼ばれていたら一度だけ警告)
		void CheckMainThread(const char* a_funcName) const;

		// ---- Update の中身 ----
		void HandleWatchEvent(const AssetWatchEvent& a_event);	// 通知を1件読み解いて保留へ積む
		void ApplyMovedAssets();			// 名前を変えたアセットのメタファイルを動かす
		bool ApplyChangedAssets();			// 既存アセットの拡張子の増減を反映する。消すのを待っているものがあれば true
		void ApplyAddedGroups();			// 新しく見つかったアセットを登録する

		// アセットツリーの更新
		void RefreshAssetTree();

		// ---- ファイル単体でのプロパティ操作(Update の中から呼ぶ) ----
		void AddFileProperty(const std::filesystem::path& a_filePath);
		void RemoveFileProperty(const std::filesystem::path& a_filePath);
		void RenameFileProperty(const std::filesystem::path& a_oldPath, const std::filesystem::path& a_newPath);

		// 名前を変えたファイルの GUID を引き継げるなら、移し先を積む
		bool TryQueueMove(const std::filesystem::path& a_oldPath, const std::filesystem::path& a_newPath);

		// 移し先が決まっているアセットか(反映前の古いパスで拾い直さないため)
		bool IsMovePending(const Core::GUID& a_guid) const;

		// アセットを含むフォルダか(消えたフォルダの通知を見分ける)
		bool IsKnownDirectory(const std::filesystem::path& a_path) const;

		// フォルダごとの変更・通知のあふれなど、個別に追えないときは全体を読み直す
		void RequestRescan(const char* a_reason);

		//-----------------------------------------------------------------------------------------------------
		// 監視スレッド
		//-----------------------------------------------------------------------------------------------------

		// 別スレッドでファイルの変更を監視する関数 : 通知をキューへ積むだけで、データベースには触らない
		void FileWatch();

		// 通知をキューへ積む(監視スレッドから)
		void PushWatchEvent(AssetWatchEvent&& a_event);

		//-----------------------------------------------------------------------------------------------------
		// どこから呼んでもよいもの(本体に触らない)
		//-----------------------------------------------------------------------------------------------------

		// 管理対象拡張子かどうか調べる
		static bool IsSupported(const std::filesystem::path& a_filepath);

		// ファイルパスの拡張子からアセットのタイプを検出(扱えなければ Unknown)
		static EAssetType GetAssetType(const std::filesystem::path& a_filePath);

		// 写しからファイルパスで GUID を引く(選び方は GetGUIDFromFilePath)
		static Core::GUID FindGUIDByPath(const AssetSnapshot& a_snapshot, const std::string& a_path);

		// GUID から、優先する拡張子を付けたファイルパスを作る
		static std::string MakeFilePath(const AssetProperty& a_prop);

	private:

		//----------------------------------------------------------------------------------------------
		// 拡張子が全部消えたアセットを、メタファイルごと消すまで待つ時間(秒)
		//
		// 保存の仕方によっては「古いファイルを退避名へ変える → 新しいファイルを元の名前へ」と
		// 一度消えてから戻ってくる。その間に消してしまうと GUID が振り直されて参照が切れるので、
		// 少しだけ待ち、戻ってきたらそのまま残す
		//----------------------------------------------------------------------------------------------
		static constexpr double EMPTY_ASSET_GRACE_SECONDS = 1.0;

		// ファイルパス(Init のあとは変えない。監視スレッドも読む)
		std::string m_assetsFilePath = {};		// アセットが入っているフォルダ

		// ---- 本体 : メインスレッドだけが触る ----
		// 種別ごとのメタデータ(添え字は EAssetType)。扱う種別と拡張子は種別の表 ASSET_TYPE_INFOS が持つ
		std::array<std::vector<AssetProperty>, static_cast<size_t>(EAssetType::Count)> m_typeMetaMap = {};
		// 管理しているすべてのアセットメタデータ
		std::unordered_map<Core::GUID, AssetProperty> m_assetMap;
		// 階層構造
		AssetNode m_assetRootNode = {};

		// ---- 読み取り用の写し : 差し替えはメインスレッド、読むのはどのスレッドからでも ----
		std::atomic<std::shared_ptr<const AssetSnapshot>> m_snapshot = {};

		// ---- 保留 : Update が通知から積み、同じ Update の中で反映する(メインスレッドだけ) ----
		std::unordered_map<EAssetType, std::vector<AssetGroup>> m_typeAssetGroupTemp = {};	// 新しく見つかったアセット
		std::unordered_map<Core::GUID, AssetProperty> m_changedAssetPropMap = { };		// 既存に対しての変更点
		std::vector<AssetMove> m_movedAssetVec = {};										// 名前を変えたアセット
		std::unordered_map<Core::GUID, std::chrono::steady_clock::time_point> m_emptiedTimeMap = {};	// 拡張子が全部消えた時刻
		bool m_isRescanRequested = false;													// 全体の読み直しが要るか
		bool m_hasPendingWork = false;														// 消すのを待っているものがあるか(次のフレームも反映する)

		// ---- メインスレッド ----
		std::thread::id m_mainThreadId = {};				// Init を呼んだスレッド
		mutable std::atomic_bool m_isThreadWarned = false;	// ほかのスレッドからの呼び出しを警告したか

		// ---- 監視スレッドとの受け渡し ----
		std::thread m_fileWatcherThread;
		std::atomic_bool m_isWatching = false;
		HANDLE m_dirHandle = INVALID_HANDLE_VALUE;			// ディレクトリハンドル

		std::mutex m_eventMutex;							// m_eventQueue を守る
		std::vector<AssetWatchEvent> m_eventQueue = {};		// 監視スレッドが積んだ通知

		// 監視スレッドだけが触る
		std::array<std::byte, 64 * 1024> m_buffer;			// 変更点
		std::filesystem::path m_renameOldPath = {};			// 名前変更の前の名前(次の通知で対になる)
	};
}
