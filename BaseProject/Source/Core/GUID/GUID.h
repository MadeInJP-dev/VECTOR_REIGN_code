#pragma once

namespace Core
{
	struct GUID
	{
		UUID value;

		GUID() { std::memset(&value, 0, sizeof(UUID)); }

		/// <summary>文字列から生成するコンストラクタ</summary>
		explicit GUID(const std::string& a_str) { FromString(a_str); }

		/// <summary>新たに作成</summary>
		void Create();

		/// <summary>文字列へ変換</summary>
		std::string String() const;

		/// <summary>文字列からの再生</summary>
		void FromString(const std::string& a_str);

		/// <summary>ハッシュの取得</summary>
		size_t Hash() const noexcept;

		// 宇宙船が定義されていなさそうだから
		// 自分でオペレーター定義
		bool operator==(const GUID& other) const
		{
			return InlineIsEqualGUID(value,other.value);
		}

		
		bool IsValid() const {
			// valueが全て0でないことをチェック
			static const UUID ZERO = {};
			return memcmp(&value, &ZERO, sizeof(UUID)) != 0;
		}
	};

	inline const GUID DEFAULT_GUID = {};
}

namespace std
{
	template<>
	struct hash<Core::GUID>
	{
		size_t operator()(const Core::GUID& g) const noexcept
		{
			return g.Hash();
		}
	};
}
