#pragma once

#include "SystemContext.h"
#include "QueryCache.h"

namespace Engine::ECS
{
	// システムの実行方法
	enum class ETaskExec : uint8_t { MainThread, Job };

	/// <summary>システムの実行情報（ジョブ）を保持する</summary>
	struct SystemTask
	{
		std::string name = {};
		Signature readSig;											// 読み込みのみを行うコンポーネント
		Signature writeSig;											// 書き込みを行うコンポーネント軍
		ResourceSignature resReadSig;								// 読み込みのみを行うリソース
		ResourceSignature resWriteSig;								// 書き込みを行うリソース

		// 絞り込み(クエリの配列)を通さずに読み書きするコンポーネント(TaskAccess::Reads / Writes)。
		// 別のエンティティに届きうるので、これが絡む衝突はアーキタイプでは見分けない
		Signature lookupReadSig;
		Signature lookupWriteSig;

		// 明示の順序(同じフェーズのタスク名) : 読み書きの依存より優先する
		std::vector<std::string> afterNames;						// このタスクより先に走らせるもの
		std::vector<std::string> beforeNames;						// このタスクより後に走らせるもの

		std::function<void(SystemTask&, const SystemContext&)> executeFunc;	// チャンク処理(自身のタスクを受け取る)
		QueryCache query;											// クエリ結果(RegisterTask のみ使う。カスタムタスクは空のまま)

		ETaskExec exec = ETaskExec::MainThread;						// システムの実行方法

		// チャンク分割で回すための口 : RegisterTaskのみ CustomTaskはnullptr
		// メインスレッドでクエリを解決後チャンク数を返す
		std::function<uint32_t(SystemTask&, const SystemContext&)> prepareFunc;

		// [begin,end)のチャンクを処理(end は含まない)
		std::function<void(SystemTask&, const SystemContext&, uint32_t, uint32_t)>executeRangeFunc;
	};

	/// <summary>待ち合わせの相手1つ</summary>
	struct TaskWait
	{
		uint32_t index = 0;				// 同じフェーズでの並び位置(自分より前)
		bool isPerArchetype = false;	// 衝突がクエリの配列越しだけ : 実行時にアーキタイプが重なるときだけ待つ
	};

	struct CompileTask
	{
		SystemTask* pTask = nullptr;
		std::vector<TaskWait> waitVec;			// 同じフェーズで自分より前にあり、衝突するJobタスク

		// 直近の実行で、アーキタイプが重ならず待たずに済んだか(waitVec と同じ並び。診断用)
		std::vector<uint8_t> isSkippedVec;
	};
}
