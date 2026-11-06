#pragma once

// CreateMetaData() の戻り値の型を名乗るだけなので前方宣言で足りる
#include "Core/JSONHelper/JSONForward.h"
#include "AssetTypes.h"
namespace Engine::Resource
{
	// アセットグループ : タイプごとに分けるプロパティを作る中間素材
	// 初回にできたものを基準として集める
	struct AssetGroup
	{
		std::string					type = "";			// タイプ : 初回のものを入れる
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

	//==========================================================================================
	// ゲームに使用する外部アセットを管理する
	//
	// ---- スレッドについて ----
	// ・ディレクトリの監視は別スレッドで回り、届いた変更を「保留」に積むだけ。
	//   保留をデータベース本体へ反映するのは Update()(メインスレッド)だけ。
	// ・本体(m_assetMap / m_typeMetaMap / m_assetRootNode)を書き換えるのはメインスレッドだけ。
	//   Init / CreateMetaFileForAllAssets / CreateRuntimeData / AddMetaData / Update がそれに当たる。
	// ・文字列・GUID・写しを返す関数は、共有ロックを取るのでどのスレッドから呼んでもよい
	//   (ロード中のワーカーはこちらを使う)。
	// ・ポインタや参照を返す関数(GetAssetProperty / FindAssetProperty / GetTypeMetaVec /
	//   GetAssetRootNode)はメインスレッド専用。返った先は次の Update で書き換わりうるので、
	//   フレームをまたいで持たないこと。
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
		/// アセットの上位フォルダと作成拡張子を指定し、必要なら監視スレッドを立てる
		/// </summary>
		/// <param name="a_assetFilePath">アセットが入っているフォルダ</param>
		/// <param name="a_metafileExtension">作るメタファイルの拡張子</param>
		/// <param name="a_isWatch">起動中のファイルの出し入れを監視するか(しなければ起動時のものだけ)</param>
		void Init(
			const std::string& a_assetFilePath,
			const std::string& a_metafileExtension,
			bool a_isWatch = true
		);

		/// <summary>
		/// 監視スレッドを止めてハンドルを閉じる
		/// </summary>
		void Release();

		/// <summary>
		/// 読み込みたい種別と拡張子を登録する
		/// </summary>
		/// <param name="a_data">種別と拡張子</param>
		void AddSupporedExtensions(const TypeExtension& a_data);

		/// <summary>
		/// アセットフォルダ以下を検索して、すべてのアセットにメタファイルを作る
		/// </summary>
		void CreateMetaFileForAllAssets();

		/// <summary>
		/// メタファイルを読み、ランタイム用の情報へ変換する
		/// </summary>
		void CreateRuntimeData();

		//-----------------------------------------------------------------------------------------------------
		// 更新
		//-----------------------------------------------------------------------------------------------------

		/// <summary>
		/// 監視スレッドが積んだ変更を反映する(メインスレッド)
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
		// 監視は別スレッドなのでGUIDが決まるのが翌フレームになり、これらには間に合わない
		//-------------------------------------------------------------------------------------------------

		/// <summary>
		/// メタファイルを先に作って GUID を発行する(メインスレッド)
		/// </summary>
		/// <param name="a_newFilePath">拡張子なしのベースパス</param>
		/// <param name="a_type">アセットの種別</param>
		/// <returns>発行した(またはすでにあった)GUID</returns>
		Core::GUID AddMetaData(const std::string& a_newFilePath,const std::string& a_type);

		/// <summary>
		/// データベース内に GUID が存在するか
		/// </summary>
		/// <param name="a_guid">調べる GUID</param>
		/// <returns>登録されていれば true</returns>
		bool IsValid(const Core::GUID& a_guid) const;

		// ---- 値で返すアクセサ : どのスレッドからでもよい ----
		std::string GetFilePathFromGUID(const std::string& a_guid) const;		// GUIDから現在のファイルパスを取得
		std::string GetFilePathFromGUID(const Core::GUID& a_guid) const;		// GUIDから現在のファイルパスを取得
		std::string GetBaseFilePathFromGUID(const Core::GUID& a_guid) const;	// ベースファイルパスの取得
		std::string GetFileNameFromGUID(const Core::GUID& a_guid) const;		// ファイルネームの取得
		std::string GetTypeFromGUID(const Core::GUID& a_guid) const;			// 種別の取得(見つからなければ空)
		Core::GUID GetGUIDFromFilePath(const std::string& a_path) const;		// ファイルパスからGUIDを取得

		/// <summary>
		/// GUID からメタ情報の写しを引く。見つからなくてもログを出さない
		/// </summary>
		/// <param name="a_guid">引く GUID</param>
		/// <returns>見つからなければ空</returns>
		std::optional<AssetProperty> GetAssetPropertyCopy(const Core::GUID& a_guid) const;

		/// <summary>
		/// ファイルパスからメタ情報の写しを引く(拡張子は無視する)
		/// </summary>
		/// <param name="a_filePath">アセットのパス</param>
		/// <returns>見つからなければ空</returns>
		std::optional<AssetProperty> GetAssetPropertyCopy(const std::string& a_filePath) const;

		// 初期化のときに登録したきり変わらないので、ロックは要らない
		const std::unordered_map<std::string, TypeExtension>& GetAssetTypeExtensionsMap() const;

		// ---- ポインタ・参照で返すアクセサ : メインスレッド専用 ----
		const AssetNode& GetAssetRootNode() const { return m_assetRootNode; }		// アセット構造取得
		std::span<const AssetProperty> GetTypeMetaVec(const std::string& a_type) const;		// 指定したタイプのメタ配列取得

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
		// ロックを取らない実装
		//
		// m_mutex は std::shared_mutex なので同じスレッドから二重に取れない(共有ロックでも不可)。
		// ロック済みの関数から公開関数を呼ぶと固まるか未定義動作になるため、
		// 処理をまたぐときは公開関数ではなくこちらを呼ぶこと。
		// 呼ぶ側が m_mutex を取っていることが前提。
		//-----------------------------------------------------------------------------------------------------

		// アセットフォルダ以下を検索して、すべてのアセットにメタファイルを作る
		void CreateMetaFileForAllAssetsInternal();

		// ランタイム用情報へと変換
		// a_isListSkipped : 実体の無いメタファイルを1件ずつ警告に出すか(false なら数だけ)
		void CreateRuntimeDataInternal(bool a_isListSkipped = true);

		// GUID から実体を引く(無ければ nullptr)
		const AssetProperty* FindPropertyInternal(const Core::GUID& a_guid) const;

		// ファイルパスから GUID を引く(拡張子は無視する)
		Core::GUID GetGUIDFromFilePathInternal(const std::string& a_path) const;

		// GUID から、優先する拡張子を付けたファイルパスを作る
		std::string GetFilePathFromGUIDInternal(const Core::GUID& a_guid) const;

		// 本体へ登録・上書きする(種別ごとの一覧も一緒にそろえる)
		void UpsertPropertyInternal(const AssetProperty& a_prop);

		// 本体から取り除く(種別ごとの一覧からも)
		void ErasePropertyInternal(const Core::GUID& a_guid);

		// ---- Update の中身 ----
		void ApplyMovedAssets();			// 名前を変えたアセットのメタファイルを動かす
		bool ApplyChangedAssets();			// 既存アセットの拡張子の増減を反映する。消すのを待っているものがあれば true
		void ApplyAddedGroups();			// 新しく見つかったアセットを登録する

		// 別スレッドでファイルの変更を監視する関数
		void FileWatch();

		// 管理対象拡張子かどうか調べる
		bool IsSupported(const std::filesystem::path& a_filepath) const;

		// アセットツリーの更新
		void RefreshAssetTree();

		// ---- ファイル単体でのプロパティ操作(監視スレッドから呼ぶ) ----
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

		// ファイルパスの拡張子からアセットのタイプを検出
		std::string GetAssetType(const std::filesystem::path& a_filePath) const;

	private:

		//----------------------------------------------------------------------------------------------
		// 拡張子が全部消えたアセットを、メタファイルごと消すまで待つ時間(秒)
		//
		// 保存の仕方によっては「古いファイルを退避名へ変える → 新しいファイルを元の名前へ」と
		// 一度消えてから戻ってくる。その間に消してしまうと GUID が振り直されて参照が切れるので、
		// 少しだけ待ち、戻ってきたらそのまま残す
		//----------------------------------------------------------------------------------------------
		static constexpr double EMPTY_ASSET_GRACE_SECONDS = 1.0;

		// ファイルパス
		std::string m_assetsFilePath = {};		// アセットが入っているフォルダ
		std::string m_metafileExtension = {};	// 作成するメタファイルの拡張子

		// 管理しているタイプと拡張子
		std::unordered_map<std::string, TypeExtension> m_assetTypeExtensionsMap;
		// 対応しているファイル拡張子ごとのメタデータ
		std::unordered_map<std::string, std::vector<AssetProperty>> m_typeMetaMap = {};
		// 管理しているすべてのアセットメタデータ
		std::unordered_map<Core::GUID, AssetProperty> m_assetMap;

		// 階層構造
		AssetNode m_assetRootNode = {};

		// ランタイム中のディレクトリ管理
		std::thread m_fileWatcherThread;
		std::atomic_bool m_isWatching = false;
		mutable std::shared_mutex m_mutex;		// 読むだけなら共有、書き換えと保留の操作は排他

		std::atomic_bool m_isDirtyDir = false;		// ディレクトリ以下で変更があったかどうか
		HANDLE m_dirHandle;				// ディレクトリハンドル

		// 中間バッファ(監視スレッドだけが触る)
		std::array<std::byte, 64 * 1024> m_buffer;											// 変更点
		std::filesystem::path m_renameOldPath = {};											// 名前変更の前の名前(次の通知で対になる)

		// 保留 : 監視スレッドが積み、Update が反映する(m_mutex で守る)
		std::unordered_map<std::string, std::vector<AssetGroup>> m_typeAssetGroupTemp = {};	// 変更をためるバッファ
		std::unordered_map<Core::GUID, AssetProperty> m_changedAssetPropMap = { };		// 既存に対しての変更点
		std::vector<AssetMove> m_movedAssetVec = {};										// 名前を変えたアセット
		bool m_isRescanRequested = false;													// 全体の読み直しが要るか

		// 拡張子が全部消えた時刻(Update だけが触る)
		std::unordered_map<Core::GUID, std::chrono::steady_clock::time_point> m_emptiedTimeMap = {};
	};
}
