#pragma once

namespace Engine::ECS
{
	/// <summary>
	/// 開発用 : ECS 基盤の動作を確かめる(起動設定 isECSProfileLog が ON のとき、起動時に1回だけ呼ぶ)
	/// </summary>
	/// <remarks>
	/// 世代付き ID・末尾を詰める削除・引っ越し・借りているものの返却・クエリのキャッシュを確かめる。
	/// 基盤を直すときの安全網で、結果は ECSProfileLog.txt に書く。Debug では食い違うと ENGINE_ERRLOG で止まる。
	/// 確認用の型だけを登録した一時的な ECSEngine を使う。本物の ECSEngine を作る前に呼ぶこと
	/// (型ごとの番号はプロセスに1組なので、同時には持てない)
	/// </remarks>
	void RunSelfCheck();
}
