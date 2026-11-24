#pragma once

namespace App::Component
{
	/// <summary>
	/// 死亡モーション(SimpleDeathMotionComponent)が落下中に出す煙のエフェクトに付ける印。
	///
	/// ・付けるのは SimpleDeathMotionSystem。煙は持ち主の子(位置だけ親に付いて行く)として出す。
	/// ・煙は遅延生成なので、出した側は煙のエンティティ ID を知らない。
	///   そこで煙の側が親の SimpleDeathMotionComponent を見て、落下中だけ再生する
	///   (地面についたら止まり、親が消えるときに一緒に消える)。
	/// ・実行中にだけ出すものなので保存しない(TransientTag も付ける)。
	/// </summary>
	struct DeathSmokeTag
	{
	};
}
