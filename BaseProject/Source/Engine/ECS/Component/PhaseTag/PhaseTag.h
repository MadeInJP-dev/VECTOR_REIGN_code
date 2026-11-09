#pragma once
//==========================================================================================
//
// ライフサイクルのフェーズタグ
//
// エンティティが「今どの段階にいるか」を表すタグ。World が毎フレームこの順に張り替えていく。
//
//   PostDeserializeTag : 保存データから復元した直後。GUIDやハンドルの貼り直し
//   AwakeTag           : 参照の解決。必要なリソースが届くまでここで待つ
//   StartTag           : 領域確保などの一度きりの初期化
//   ActiveTag          : 通常運転
//   ReleaseTag         : 消える前の後始末(借りているものを返す)
//
// IsQueryOnlyTag を特殊化して「絞り込みには使うが、実行順を決める依存(read/write)には
// 数えない型」と宣言している。
//
// これを宣言しないと、ActiveTask が先頭に ActiveTag を非constで足すために
// 「全ての ActiveTask が ActiveTag の書き手」になり、ActiveTag を読む
// ActiveCustomTask との間で循環が成立してトポロジカルソートが失敗する。
//
//==========================================================================================

#include "PostDeserializeTag.h"
#include "AwakeTag.h"
#include "StartTag.h"
#include "ActiveTag.h"
#include "ReleaseTag.h"

namespace Engine::ECS
{
	template<> struct IsQueryOnlyTag<PostDeserializeTag>	: std::true_type {};
	template<> struct IsQueryOnlyTag<AwakeTag>				: std::true_type {};
	template<> struct IsQueryOnlyTag<StartTag>				: std::true_type {};
	template<> struct IsQueryOnlyTag<ActiveTag>				: std::true_type {};
	template<> struct IsQueryOnlyTag<ReleaseTag>			: std::true_type {};
}
