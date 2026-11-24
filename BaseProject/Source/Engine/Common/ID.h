#pragma once
namespace Engine
{
	/// <summary>
	/// デフォルトは uint32_t型 のID Strong Typeクラス
	///
	/// 番号の型の使い分け :
	///   ID / Index  数値に型を付けて取り違えを防ぐだけ(中身は同じ)。名前で「識別子」か「配列の位置」かを表す
	///   Handle      世代つき。指していたものが消えて席が使い回されても、古いハンドルだと分かる(プールが配る)
	/// </summary>
	/// <typeparam name="Tag">型</typeparam>
	/// <typeparam name="T">内部数値</typeparam>
	template<class Tag, class T = uint32_t>
	struct ID
	{
		// 実数値 : IDとして判別する用
		T value = std::numeric_limits<T>::max();

		/// <summary>空生成用コンストラクタ</summary>
		constexpr ID() = default;

		/// <summary>初期値を入れてのコンストラクタ</summary>
		constexpr explicit ID(T a_value)
			: value(a_value)
		{}

		/// <summary>
		/// 有効チェック
		/// </summary>
		/// <returns>正常値なら true</returns>
		[[nodiscard]]
		constexpr bool IsValid() const
		{
			return value != std::numeric_limits<T>::max();
		}

		// 同型どうしのオペレーター
		constexpr auto operator<=>(const ID&) const = default;
	};
}

namespace std
{
	/// <summary>マップのキーに使う用のハッシュ</summary>
	template<class Tag,class T>
	struct hash<Engine::ID<Tag, T>>
	{
		size_t operator()(const Engine::ID<Tag, T>& a_id) const noexcept
		{
			return std::hash<T>{}(a_id.value);
		}
	};
}