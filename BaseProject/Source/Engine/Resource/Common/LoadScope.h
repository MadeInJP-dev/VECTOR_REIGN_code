#pragma once
//==========================================================================================
//
// 読み込みの「場」
//
// リソースの寿命は、参照の数ではなく「どの場が読んだか」で決める。
// 場は、シーン・ロード画面・エディターのプレビュー・エンジン(ずっと)のように、
// 一緒に始まって一緒に終わる持ち主のまとまり。
//
//   ・読み込みを頼むと、そのとき立っている場がリソースに記録される(すでに読んであれば足される)
//   ・場が終わったら外す(ResourceManager::ReleaseLoadScope)
//   ・シーンの切れ目の片付けで、生きている場に1つも属さないものを捨てる
//
// 「今の場」はスレッドごとに持つ。立てるのは場の持ち主(BaseScene など)で、
// ScopedLoadScope で囲んだ間だけ効く。ジョブへ流した処理は、積んだときの場を持って走る
// (JobSystem が受け渡す)。何も立っていなければエンジンの場(PERSISTENT_LOAD_SCOPE)になる
//
//==========================================================================================
namespace Engine::Resource
{
	// 場の番号(0〜63)と、場の集まりを表すビット
	using LoadScopeID = uint8_t;
	using LoadScopeMask = uint64_t;

	// 場の数の上限(LoadScopeMask のビット数)
	inline constexpr size_t MAX_LOAD_SCOPE_COUNT = 64;

	// エンジンの場 : 終わらない。場を立てていないところでの読み込みはここに入る
	inline constexpr LoadScopeID PERSISTENT_LOAD_SCOPE = 0;

	/// <summary>
	/// 場の番号をビットにする
	/// </summary>
	/// <param name="a_id">場の番号</param>
	/// <returns>その場だけが立ったビット</returns>
	constexpr LoadScopeMask ToLoadScopeMask(LoadScopeID a_id)
	{
		return LoadScopeMask(1) << a_id;
	}

	namespace Internal
	{
		// このスレッドで今立っている場
		inline thread_local LoadScopeID t_currentLoadScope = PERSISTENT_LOAD_SCOPE;
	}

	/// <summary>
	/// このスレッドで今立っている場
	/// </summary>
	/// <returns>場の番号(何も立っていなければエンジンの場)</returns>
	inline LoadScopeID GetCurrentLoadScope()
	{
		return Internal::t_currentLoadScope;
	}

	/// <summary>
	/// 囲んだ間だけ、このスレッドの「今の場」を差し替える
	/// </summary>
	/// <remarks>抜けるときに元へ戻すので、入れ子にしてよい</remarks>
	class ScopedLoadScope
	{
	public:

		/// <summary>
		/// 今の場を差し替える
		/// </summary>
		/// <param name="a_id">立てる場</param>
		explicit ScopedLoadScope(LoadScopeID a_id)
			: m_prevID(Internal::t_currentLoadScope)
		{
			Internal::t_currentLoadScope = a_id;
		}

		/// <summary>
		/// 元の場へ戻す
		/// </summary>
		~ScopedLoadScope()
		{
			Internal::t_currentLoadScope = m_prevID;
		}

		ScopedLoadScope(const ScopedLoadScope&) = delete;
		ScopedLoadScope& operator=(const ScopedLoadScope&) = delete;

	private:

		LoadScopeID m_prevID = PERSISTENT_LOAD_SCOPE;		// 囲む前に立っていた場
	};
}
