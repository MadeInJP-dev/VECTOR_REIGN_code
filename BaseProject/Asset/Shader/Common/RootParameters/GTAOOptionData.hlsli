// GTAO(Ground Truth Ambient Occlusion)の調整値。
//
// ※ CPU 側にはまだ対応する構造体が無い。作るときは並びを合わせること
//   (16 バイト区切りをまたがないように float4 単位で並べている)
#ifndef ROOTPARAM_GTAO_OPTION_DATA_HLSLI
#define ROOTPARAM_GTAO_OPTION_DATA_HLSLI

struct GTAOOptionData
{
	float radius;			// 遮蔽を探す半径(ワールド / ビュー空間の長さ)
	float radiusMaxPx;		// 画面上での半径の上限(ピクセル)。カメラに近い面で探す範囲が広がりすぎないように
	float falloffRange;		// 半径の端で遮蔽を弱めていく幅(radius に対する割合 0〜1)
	float thickness;		// 物の厚みの見込み。薄い物の裏まで遮蔽とみなさないための値

	uint sliceCount;		// 1 ピクセルあたりのスライス(方向)の数
	uint stepCount;			// 1 スライスの片側あたりの歩数
	float intensity;		// 仕上げの強さ(ao = pow(ao, intensity) など)
	uint frameIndex;		// フレームごとに変える乱数の種(スライスの向き・歩きはじめをずらす)
};

#endif
