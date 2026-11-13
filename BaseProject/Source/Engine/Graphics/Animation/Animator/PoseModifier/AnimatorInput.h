#pragma once

#include "../AnimatorParam.h"

namespace Engine::Graphics::Animation
{
	// 入力の枠の数(1体ぶんの入力は、この数の値を並べた配列)
	inline constexpr uint32_t ANIMATOR_MAX_INPUTS = 16;

	/// <summary>
	/// 入力の型(保存値は番号なので、足すときは末尾へ)
	/// </summary>
	enum class EAnimatorInputType : uint8_t
	{
		Float = 0,
		Bool,
		Vector3,
		Quaternion,
	};

	/// <summary>型の名前を返す(エディターの表示用)</summary>
	/// <param name="a_type">型</param>
	/// <returns>型の名前</returns>
	const char* GetAnimatorInputTypeName(EAnimatorInputType a_type);

	//===========================================
	// 入力の定義(設計図側)
	//
	// アニメーターが一覧で持つ。並びの番号がそのまま値の枠の番号になる。
	// ポーズ処理は使う入力を名前のハッシュで指し、読み込み時に番号へ直す。
	// 何を書くか(意味づけ)は、入力を書く側(ECS のシステム)が名前で決める。
	//===========================================
	struct AnimatorInputDef
	{
		std::string name;									// 入力名
		UINT hash = 0;										// 名前ハッシュ値(保存しない。読み込みで名前から作る)
		EAnimatorInputType type = EAnimatorInputType::Float;	// 型

		/// <summary>保存・読み込み。読み込みでは名前からハッシュを作り直す</summary>
		/// <param name="a_ar">保存先・読み込み元</param>
		void Archive(Persistence::Archive& a_ar);
	};

	/// <summary>
	/// 定義の一覧から、ハッシュで番号を引く
	/// </summary>
	/// <param name="a_inputs">入力の定義</param>
	/// <param name="a_hash">入力名のハッシュ</param>
	/// <returns>番号。無ければ ANIMATOR_INVALID_INDEX</returns>
	uint32_t FindInputIndex(const std::vector<AnimatorInputDef>& a_inputs, UINT a_hash);

	//===========================================
	// 入力を指す参照(ポーズ処理の設定が持つ)
	//
	// 保存するのは名前のハッシュだけ。番号は読み込み時(Animator::RebuildReferences)に直す。
	// 指した入力が無い・型が違うときは番号が無効のままで、読む側は既定値を使う。
	//===========================================
	struct AnimatorInputRef
	{
		UINT hash = 0;									// 入力名のハッシュ(0 なら何も指さない)
		uint32_t index = ANIMATOR_INVALID_INDEX;		// 読み込み時に解決する値(保存しない)

		AnimatorInputRef() = default;

		/// <summary>名前で指す</summary>
		/// <param name="a_name">入力名</param>
		explicit AnimatorInputRef(std::string_view a_name) : hash(Core::String::ToHash(a_name)) {}
	};

	//===========================================
	// AnimatorInput(実行中側)
	//
	// ECS から毎フレーム渡す、ポーズの計算に使う連続値。1体ごとに持つ。
	// ステートの条件に使う ParamSet とは分け、ハッシュを引かない番号付きの枠にしている。
	// 枠の意味(どの番号に何が入るか)は、設計図の入力の定義が決める。
	// 書かれていない枠はゼロ(Float 0 / Bool false / Vector3 ゼロ / Quaternion 単位)として読む。
	//===========================================
	struct AnimatorInput
	{
		std::array<Math::Vector4, ANIMATOR_MAX_INPUTS> values = {};

		/// <summary>Float を書く(範囲外の番号は無視する)</summary>
		void SetFloat(uint32_t a_index, float a_value) { if (a_index < ANIMATOR_MAX_INPUTS) values[a_index] = Math::Vector4(a_value, 0.0f, 0.0f, 0.0f); }
		/// <summary>Bool を書く(範囲外の番号は無視する)</summary>
		void SetBool(uint32_t a_index, bool a_value) { SetFloat(a_index, a_value ? 1.0f : 0.0f); }
		/// <summary>Vector3 を書く(範囲外の番号は無視する)</summary>
		void SetVector3(uint32_t a_index, const Math::Vector3& a_value) { if (a_index < ANIMATOR_MAX_INPUTS) values[a_index] = Math::Vector4(a_value.x, a_value.y, a_value.z, 0.0f); }
		/// <summary>Quaternion を書く(範囲外の番号は無視する)</summary>
		void SetQuaternion(uint32_t a_index, const Math::Quaternion& a_value) { if (a_index < ANIMATOR_MAX_INPUTS) values[a_index] = Math::Vector4(a_value.x, a_value.y, a_value.z, a_value.w); }

		/// <summary>Float を読む</summary>
		/// <param name="a_ref">指す入力</param>
		/// <param name="a_default">指す入力が無いときの値</param>
		float GetFloat(const AnimatorInputRef& a_ref, float a_default = 0.0f) const
		{
			return (a_ref.index < ANIMATOR_MAX_INPUTS) ? values[a_ref.index].x : a_default;
		}

		/// <summary>Bool を読む</summary>
		/// <param name="a_ref">指す入力</param>
		/// <param name="a_default">指す入力が無いときの値</param>
		bool GetBool(const AnimatorInputRef& a_ref, bool a_default = false) const
		{
			return (a_ref.index < ANIMATOR_MAX_INPUTS) ? (values[a_ref.index].x != 0.0f) : a_default;
		}

		/// <summary>Vector3 を読む(指す入力が無ければゼロ)</summary>
		/// <param name="a_ref">指す入力</param>
		Math::Vector3 GetVector3(const AnimatorInputRef& a_ref) const
		{
			if (a_ref.index >= ANIMATOR_MAX_INPUTS) return {};
			const Math::Vector4& _v = values[a_ref.index];
			return Math::Vector3(_v.x, _v.y, _v.z);
		}

		/// <summary>Quaternion を読む(指す入力が無い・長さ 0 なら単位)</summary>
		/// <param name="a_ref">指す入力</param>
		Math::Quaternion GetQuaternion(const AnimatorInputRef& a_ref) const
		{
			if (a_ref.index >= ANIMATOR_MAX_INPUTS) return Math::Quaternion::Identity();
			const Math::Vector4& _v = values[a_ref.index];
			const Math::Quaternion _quat(_v.x, _v.y, _v.z, _v.w);
			return (_quat.LengthSquared() < 1e-6f) ? Math::Quaternion::Identity() : _quat;
		}
	};
}
