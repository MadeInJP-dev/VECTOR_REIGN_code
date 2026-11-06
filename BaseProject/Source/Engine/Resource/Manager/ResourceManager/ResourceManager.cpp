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
	// 参照カウントが 0 のものだけを破棄する。数えているのは実際の持ち主
	// (ResourceRef と、ECS側が Acquire で取った参照)だけで、走査で数え直すことはしない。
	//
	// 呼ぶのはシーンの切れ目(SceneManager::PopScene でシーンが1つも残らなくなったとき)。
	// 参照が 0 になった瞬間に捨てないのは、同じシーンの中で出し直すたびに
	// 読み直しが走るのを避けるため(実質シーン内のキャッシュとして残す)。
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
		ForEachResourceType([this](auto a_tag)
			{
				using T = typename decltype(a_tag)::type;
				if constexpr (GetAssetTypeInfo(AssetTraits<T>::TYPE).isSweepable)
				{
					SweepUnused<T>();
				}
			});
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
	{
		ENGINE_ERRLOG(s_pInstance == nullptr, "ResourceManager は1つだけ作ること");
		s_pInstance = this;
		AliveFlag() = true;
	}
	ResourceManager::~ResourceManager()
	{
		// 以降 ResourceRef のデストラクタなどからアクセスされないようにする。
		// メンバ(プール)が壊れるのはこの本体を抜けた後で、そこで中身の ResourceRef が
		// 参照を返しに来るが、生存フラグを見て引き返す
		AliveFlag() = false;
		s_pInstance = nullptr;
	}
}