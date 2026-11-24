#pragma once
//==========================================================================================
//
// ResourceID (Engine::Graphics::Pipeline)
//
// 仮想リソースの「同一性」であり、そのまま「参照」でもある。
// どのパスのどの出力ピンが作ったリソースかを表す。
//
// 参照はこの識別子だけで行う(配列の添字のような別の書き方を持たない)。
// 同じものを指すのに2通りの書き方があると食い違いの余地が生まれるため。
// 引き直しは ResourceRegistry の対応表1回で済む
//
//==========================================================================================
namespace Engine::Graphics::Pipeline
{
	//======================================================================================
	// 仮想リソースの識別子
	//
	// 「どのパスのどの出力ピンが作ったリソースか」。
	//
	// リソース名(文字列)を同一性にすると、同じパスクラスを2つ置いたとき出力名がぶつかり、
	// 黙って1枚のテクスチャへ相乗りしてしまう。
	// 作り手のインスタンスと出力ピンで決めれば、何個並べても勝手に別物になる。
	// パスの型ID(ID<Pass>)ではなくインスタンスのGUIDなのはそのため。
	// 型IDは同じクラスを2つ置くと被るので、インスタンスの識別には使えない。
	//
	// 名前は表示用のラベルとして残っているだけで、同一性には関わらない。
	// 例外はグラフの外から差し込まれるリソースで、
	// 差し込む側とパス側が名前で待ち合わせるしかないため、そこだけ名前から起こす
	//======================================================================================
	struct ResourceID
	{
		static constexpr uint32_t INVALID_SLOT_ID = static_cast<uint32_t>(-1);

		Core::GUID passGUID = {};					// 作ったパス : 外部リソースなら空のまま
		uint32_t slotID = INVALID_SLOT_ID;			// その出力スロットID : 外部リソースなら名前のハッシュ

		bool IsValid() const { return slotID != INVALID_SLOT_ID; }

		bool operator==(const ResourceID& a_other) const
		{
			return slotID == a_other.slotID && passGUID == a_other.passGUID;
		}
		bool operator!=(const ResourceID& a_other) const { return !(*this == a_other); }

		/// <summary>パスの出力ピンから起こす : 同じクラスを何個置いても別物になる</summary>
		static ResourceID FromOutputSlot(const Core::GUID& a_passGUID, uint32_t a_slotID);

		/// <summary>
		/// グラフの外から差し込まれるリソースから起こす。
		/// 作り手のパスが居ないので GUID は空のまま。
		/// パスの出力は必ず有効なGUIDを持つので、こちらとぶつかることはない
		/// </summary>
		static ResourceID FromImportName(const std::string& a_name);
	};
}

namespace std
{
	/// <summary>仮想リソースの対応表の鍵に使う</summary>
	template<>
	struct hash<Engine::Graphics::Pipeline::ResourceID>
	{
		size_t operator()(const Engine::Graphics::Pipeline::ResourceID& a_id) const noexcept
		{
			const size_t _hash = a_id.passGUID.Hash();
			return _hash ^ (static_cast<size_t>(a_id.slotID)
				+ 0x9e3779b97f4a7c15ull + (_hash << 6) + (_hash >> 2));
		}
	};
}
