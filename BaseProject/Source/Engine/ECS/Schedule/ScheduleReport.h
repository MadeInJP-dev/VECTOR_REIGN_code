#pragma once

#include "SystemTask.h"

namespace Engine::ECS
{
	//------------------------------------------------------------------------------------------
	// 並びの決め方
	//
	// フェーズ内の並びは次の2つの辺で決める。
	//   ・明示の順序 : TaskAccess::After / Before で宣言したもの(最優先)
	//   ・RAW        : 読む側を、同じものを書く側の後へ(既定の並べ方)
	// 明示の順序で「読む側が先」と決まっている組では、その RAW は使わない。
	// 読み書きが往復する組(例 : A が X を書いて Y を読み、B が Y を書いて X を読む)は
	// RAW だけでは循環するので、明示の順序を1つ足して向きを決める。
	//
	// 書き手同士や「読んだ後に書く」組み合わせには RAW の辺が張られないので、
	// 明示の順序が無ければ段と登録順で並んでいるにすぎない(= 前後が決まっていない)。
	//------------------------------------------------------------------------------------------

	// [from][to] = from の後に to が走る
	using ScheduleAdjacency = std::vector<std::vector<uint8_t>>;

	//------------------------------------------------------------------------------------------
	// 並びの診断(Sort のたびに作り直す。実行には使わない)
	//------------------------------------------------------------------------------------------

	/// <summary>衝突しているのに、順序(明示・RAW)の経路で前後が保証されていない組</summary>
	struct ScheduleAmbiguity
	{
		const SystemTask* pEarlier = nullptr;	// 今の並びで先に走る方
		const SystemTask* pLater = nullptr;		// 今の並びで後に走る方
		Signature conflictSig;					// ぶつかっているコンポーネント
		ResourceSignature resConflictSig;		// ぶつかっているリソース
	};

	/// <summary>フェーズ1つぶんの診断</summary>
	struct PhaseScheduleReport
	{
		bool isSorted = true;								// トポロジカルソートが成功したか
		std::vector<const SystemTask*> cyclicTaskVec;		// 循環に巻き込まれ、登録順で末尾に足されたもの
		std::vector<ScheduleAmbiguity> ambiguityVec;		// 前後が依存で決まっていない衝突

		// 明示の順序で打ち消した RAW(読む側, 書く側)。読む側が先に走る
		std::vector<std::pair<const SystemTask*, const SystemTask*>> overriddenRawVec;

		// 同じフェーズに見つからなかった順序の宣言(「タスク名 -> After(相手)」の形)
		std::vector<std::string> unknownOrderVec;
	};
}
