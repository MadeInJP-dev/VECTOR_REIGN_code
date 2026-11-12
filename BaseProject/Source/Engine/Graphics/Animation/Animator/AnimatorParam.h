#pragma once

namespace Engine::Graphics::Animation
{
	// 番号で引く表の「無し」。ノードやパラメーターを読み込み時に番号へ直すときに使う
	constexpr uint32_t ANIMATOR_INVALID_INDEX = UINT32_MAX;

	/// <summary>
	/// パラメーターの型
	/// </summary>
	enum class EParamType
	{
		Float,
		Int,
		Bool,
		Trigger		// 遷移の条件に使われたら false に戻る Bool
	};

	//===========================================
	// パラメーターの定義(設計図側)
	//
	// アニメーター全体で1つの一覧を持ち、全レイヤーで共有する。
	// 遷移の条件やレイヤーの重みは名前のハッシュで指す。
	//===========================================
	struct AnimatorParam
	{
		std::string name;						// パラメーター名
		UINT hash = 0;							// 名前ハッシュ値(保存しない。読み込みで名前から作る)
		EParamType type = EParamType::Float;	// パラメータータイプ

		// 型ごとのデフォルト値
		float	defaultFloat = 0.0f;
		int		defaultInt = 0;
		bool	defaultBool = false;

		/// <summary>
		/// 保存・読み込み。読み込みでは名前からハッシュを作り直す
		/// </summary>
		/// <param name="a_ar">保存先・読み込み元</param>
		void Archive(Persistence::Archive& a_ar);
	};

	//===========================================
	// アニメーターに流し込むパラメーターの値(実行中側)
	//
	// 1体ごとに持つ。定義は設計図の AnimatorParam の一覧で、ここは値だけ。
	// 値が無いときは、読む側が定義の既定値を使う。
	//===========================================
	struct ParamSet
	{
		std::unordered_map<UINT, float>	floatParams;
		std::unordered_map<UINT, int>	intParams;
		std::unordered_map<UINT, bool>	boolParams;		// Bool と Trigger

		void SetFloat(UINT a_hash, float a_value) { floatParams[a_hash] = a_value; }
		void SetInt(UINT a_hash, int a_value) { intParams[a_hash] = a_value; }
		void SetBool(UINT a_hash, bool a_value) { boolParams[a_hash] = a_value; }

		/// <summary>Trigger を立てる。遷移の条件に使われると false に戻る</summary>
		/// <param name="a_hash">パラメーター名のハッシュ</param>
		void SetTrigger(UINT a_hash) { boolParams[a_hash] = true; }

		/// <summary>Float の値を返す</summary>
		/// <param name="a_hash">パラメーター名のハッシュ</param>
		/// <param name="a_default">値が無いときに返す値(定義の既定値を渡す)</param>
		/// <returns>値</returns>
		float GetFloat(UINT a_hash, float a_default) const;

		/// <summary>Int の値を返す</summary>
		/// <param name="a_hash">パラメーター名のハッシュ</param>
		/// <param name="a_default">値が無いときに返す値(定義の既定値を渡す)</param>
		/// <returns>値</returns>
		int GetInt(UINT a_hash, int a_default) const;

		/// <summary>Bool / Trigger の値を返す</summary>
		/// <param name="a_hash">パラメーター名のハッシュ</param>
		/// <param name="a_default">値が無いときに返す値(定義の既定値を渡す)</param>
		/// <returns>値</returns>
		bool GetBool(UINT a_hash, bool a_default) const;
	};

	/// <summary>
	/// 値の箱を、定義の既定値で埋め直す
	/// </summary>
	/// <remarks>
	/// 実行中のデータを作るときに呼ぶ。先に全部の値を入れておくと、
	/// 毎フレームの書き込みでマップの要素が増えない(ワーカーの中で確保しない)
	/// </remarks>
	/// <param name="a_params">パラメーターの定義</param>
	/// <param name="a_rParamSet">埋める値の箱。定義に無い値は消す</param>
	void InitParamSet(const std::vector<AnimatorParam>& a_params, ParamSet& a_rParamSet);

	/// <summary>
	/// 定義の一覧から、ハッシュで番号を引く
	/// </summary>
	/// <param name="a_params">パラメーターの定義</param>
	/// <param name="a_hash">パラメーター名のハッシュ</param>
	/// <returns>番号。無ければ ANIMATOR_INVALID_INDEX</returns>
	uint32_t FindParamIndex(const std::vector<AnimatorParam>& a_params, UINT a_hash);
}
