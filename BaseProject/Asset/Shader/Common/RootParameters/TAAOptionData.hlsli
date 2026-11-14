// TAA の調整値。止まっている画素と動いている画素で、混ぜる割合とクリップの幅を変える。
//
//   速度(ピクセル)が staticVelocityPx 以下 → 止まっている側(feedbackStatic / gammaStatic)
//   速度(ピクセル)が movingVelocityPx 以上 → 動いている側(feedbackMoving / gammaMoving)
//   その間はなめらかにつなぐ
//
// 混ぜる割合は「今までの全フレームの平均(1/たまった枚数)」で、feedback* はその下限
//
// ※ CPU 側 Engine::Graphics::Pipeline::TAAOptionCB と並びを合わせること
#ifndef ROOTPARAM_TAA_OPTION_DATA_HLSLI
#define ROOTPARAM_TAA_OPTION_DATA_HLSLI

struct TAAOptionData
{
	float feedbackMoving;	// 動いている画素で今フレームを混ぜる割合の下限(たまる枚数の上限は 1/この値)
	float feedbackStatic;	// 止まっている画素で今フレームを混ぜる割合の下限(小さいほどたまる。1/256 まで)
	float gammaMoving;		// 動いている画素のクリップの幅(標準偏差の何倍か)
	float gammaStatic;		// 止まっている画素のクリップの幅

	float staticVelocityPx;	// これ以下の速度(ピクセル)は止まっているとみなす
	float movingVelocityPx;	// これ以上の速度(ピクセル)は動いているとみなす
	float pad0;
	float pad1;
};

#endif
