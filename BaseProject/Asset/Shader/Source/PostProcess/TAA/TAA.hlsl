
#include "../../../Common/Math/CalcNormal.hlsli"
#include "../../../Common/RootSignatureLayout.hlsli"
#include "../../../Common/RootParameters/CameraData.hlsli"

//==========================================================================================
// ルートパラメーター
//
//   0 : CBV(b0)          カメラ
//   1 : SRVの番号(t0-t4) 現在の色 + 履歴 + 速度 + 深度 + 法線
//   2 : UAVの番号(u0)    出力カラー
//==========================================================================================
#define TEMPORALACCUMULATION_ROOT_SIG \
	"RootFlags(CBV_SRV_UAV_HEAP_DIRECTLY_INDEXED), " \
	"CBV(b0)," \
	"RootConstants(num32BitConstants=5, b100),"\
	"RootConstants(num32BitConstants=1, b101),"\
	RS_STATIC_SAMPLER

// カメラデータ
cbuffer CBCamera : register(b0)
{
	CameraData g_camera;
}

// 入力
// SRVの番号(ResourceDescriptorHeap の添字)。ルート定数で届く
cbuffer PassDescriptorIndex0 : register(b100)
{
	uint g_currentColorTexIndex;
	uint g_historyColorTexIndex;
	uint g_motionVectorTexIndex;
	uint g_depthTexIndex;
	uint g_normalTexIndex;
}

Texture2D<float4> Get_currentColorTex() { Texture2D<float4> _r = ResourceDescriptorHeap[g_currentColorTexIndex]; return _r; } // 現在の色
#define g_currentColorTex Get_currentColorTex()
Texture2D<float4> Get_historyColorTex() { Texture2D<float4> _r = ResourceDescriptorHeap[g_historyColorTexIndex]; return _r; } // 過去の色
#define g_historyColorTex Get_historyColorTex()
Texture2D<float2> Get_motionVectorTex() { Texture2D<float2> _r = ResourceDescriptorHeap[g_motionVectorTexIndex]; return _r; } // モーションベクター
#define g_motionVectorTex Get_motionVectorTex()
Texture2D<float1> Get_depthTex() { Texture2D<float1> _r = ResourceDescriptorHeap[g_depthTexIndex]; return _r; } // 現在深度
#define g_depthTex Get_depthTex()
Texture2D<float2> Get_normalTex() { Texture2D<float2> _r = ResourceDescriptorHeap[g_normalTexIndex]; return _r; } // 現在法線
#define g_normalTex Get_normalTex()

// 出力
// UAVの番号(ResourceDescriptorHeap の添字)。ルート定数で届く
cbuffer PassDescriptorIndex1 : register(b101)
{
	uint g_outputTAAIndex;
}

RWTexture2D<float4> Get_outputTAA() { RWTexture2D<float4> _r = ResourceDescriptorHeap[g_outputTAAIndex]; return _r; } // 結果書き込み用
#define g_outputTAA Get_outputTAA()
// サンプラー
SamplerState g_smp : register(s0);

//==========================================================================================
// TAA で色を扱う空間
//
// 明るさを 1/(1+輝度) で縮めてから YCoCg にする(Karis の重み付け)。
// HDR のままだと、明るい画素がジッターで入ったり外れたりするだけで平均と分散が大きく動き、
// 履歴が平均されずに震える。YCoCg は輝度と色味が分かれるので、範囲の箱が色に沿う
//==========================================================================================
float3 RGBToYCoCg(float3 a_rgb)
{
	return float3(
		 0.25f * a_rgb.r + 0.5f * a_rgb.g + 0.25f * a_rgb.b,
		 0.5f  * a_rgb.r                  - 0.5f  * a_rgb.b,
		-0.25f * a_rgb.r + 0.5f * a_rgb.g - 0.25f * a_rgb.b);
}

float3 YCoCgToRGB(float3 a_ycocg)
{
	const float _tmp = a_ycocg.x - a_ycocg.z;
	return float3(_tmp + a_ycocg.y, a_ycocg.x + a_ycocg.z, _tmp - a_ycocg.y);
}

float3 ToTAASpace(float3 a_rgb)
{
	a_rgb = max(a_rgb, 0.0f);
	const float _luma = dot(a_rgb, float3(0.2126f, 0.7152f, 0.0722f));
	return RGBToYCoCg(a_rgb / (1.0f + _luma));
}

float3 FromTAASpace(float3 a_ycocg)
{
	const float3 _rgb = max(YCoCgToRGB(a_ycocg), 0.0f);
	const float _luma = dot(_rgb, float3(0.2126f, 0.7152f, 0.0722f));
	return _rgb / max(1.0f - _luma, 1e-4f);
}

// 箱の外にある履歴を、箱の中心へ向かう線で箱の面まで寄せる
float3 ClipToAABB(float3 a_color, float3 a_min, float3 a_max)
{
	const float3 _center = 0.5f * (a_max + a_min);
	const float3 _extent = 0.5f * (a_max - a_min) + 1e-5f;
	const float3 _offset = a_color - _center;
	const float3 _ratio = abs(_offset / _extent);
	const float _maxRatio = max(_ratio.x, max(_ratio.y, _ratio.z));
	return (_maxRatio > 1.0f) ? _center + _offset / _maxRatio : a_color;
}

// ルートシグネチャセット
[RootSignature(TEMPORALACCUMULATION_ROOT_SIG)]

[numthreads(8, 8, 1)]
void CSMain( uint3 DTid : SV_DispatchThreadID )
{
	// 画面サイズの取得
	float _width, _height;
	g_outputTAA.GetDimensions(_width, _height);

	// 画面外の数レッドなら早期リターン
	if (DTid.x >= _width || DTid.y >= _height) return;

	// ピクセル計算
	int2 _centerCoord = int2(DTid.xy);							// センター座標
	float2 _uv = (DTid.xy + 0.5f) / float2(_width, _height);	// UV座標
	

	// 注目画素（中心）の情報を取得
	int3 _location = int3(_centerCoord,0);
	float4 _currentColor = g_currentColorTex.Load(_location).rgba;
	float2 _velocity = g_motionVectorTex.Load(_location).rg;
	float _depth = g_depthTex.Load(_location).r;
	float3 _normal = DecsodeNormal(g_normalTex.Load(_location).rg);
	
	// -------------------------------------------------------------------------------
	// 3x3の近傍ピクセルをループ
	// min , max を取得してクランプする
	// Velocity Dilation と Variance Clipping
	
	// 統計用変数(明るさを縮めた YCoCg で数える)
	float3 _m1 = float3(0, 0, 0);		// 色の合計
	float3 _m2 = float3(0, 0, 0);		// 色の2乗の合計

	// Velocity Dilation用変数
	float _closestDepth = 1.0f;
	int2 _closestCoord = _centerCoord;

	// 今フレームの色を、ジッターでずれた標本の位置に応じて重み付けして集める。
	// 中心の1点だけを使うと、細い手すりなどは「載る/載らない」が毎フレーム入れ替わり、
	// 履歴と混ぜても平均が揺れ続ける。
	// 投影でずらした分だけ絵は右(+x)・上(NDC の +y = 画面の -y)へ動くので、
	// 画素 o の標本はずらす前の画面で o - (jx, -jy) の位置にある
	const float2 _jitterPx = g_camera.jitterOffset * float2(_width, _height) * 0.5f;
	float3 _filtered = float3(0, 0, 0);
	float _filterWeight = 0.0f;

	[unroll]
	for (int _y = -1; _y <= 1; ++_y)
	{
		[unroll]
		for (int _x = -1; _x <= 1; ++_x)
		{
			// サンプリング座標を取得
			int2 _sampleCoord = _centerCoord + int2(_x, _y);
			_sampleCoord = clamp(_sampleCoord, int2(0, 0), int2(_width - 1, _height - 1)); // 画面クランプ

			// サンプル画素を取得
			float3 _sampleColor = ToTAASpace(g_currentColorTex.Load(int3(_sampleCoord,0)).rgb);
			_m1 += _sampleColor;
			_m2 += _sampleColor * _sampleColor;

			// Blackman-Harris(幅1)をガウスで近似した重み
			const float2 _samplePos = float2(_x, _y) - float2(_jitterPx.x, -_jitterPx.y);
			const float _w = exp(-2.29f * dot(_samplePos, _samplePos));
			_filtered += _sampleColor * _w;
			_filterWeight += _w;

			// もっと手前のピクセルを探す(Velocity Dilation)
			float _d = g_depthTex.Load(int3(_sampleCoord, 0)).r;
			if(_d < _closestDepth)
			{
				_closestDepth = _d;
				_closestCoord = _sampleCoord;
			}
		}
	}

	// 平均(mu)と分散から標準偏差(sigma)を求める
	float3 _mu = _m1 / 9.0f;
	float3 _sigma = sqrt(abs(_m2 / 9.0f - _mu * _mu));

	// 係数ガンマ。
	// 小さいと箱が今フレームの色に張り付き、ジッターで箱ごと揺れて履歴が平均されない
	float _gamma = 1.0f;	// 1.0 ～ 1.25 あたりがゴーストとボケのバランスがいい
	float3 _minColor = _mu - _gamma * _sigma;
	float3 _maxColor = _mu + _gamma * _sigma;

	// 中心ではなく一番手前にあるピクセルのVelocityを使って過去UVを計算
	float2 _closestVelocity = g_motionVectorTex.Load(int3(_closestCoord,0)).rg;

	// 現在フレームから過去フレームへ再投影。
	// 速度は現在・過去ともジッターなしの行列で求めているので、ジッターの補正は足さない。
	// 履歴はジッターを平均した「揺れていない絵」なので、静止物は同じ UV をそのまま読めばよい
	// (ジッターの差を足すと、毎フレーム違う位置の履歴を読んで静止物が揺れる)
	float2 _prevUV = _uv - _closestVelocity;

	if (_prevUV.x < 0.0f || _prevUV.x > 1.0f || _prevUV.y < 0.0f || _prevUV.y > 1.0f)
	{
		g_outputTAA[_centerCoord] = _currentColor;
		return;
	}

	// 過去カラーを取得
	float3 _historyColor = ToTAASpace(g_historyColorTex.SampleLevel(g_smp, _prevUV, 0).rgb);

	// 箱の中心へ向けて切る(各成分を別々に clamp すると色がずれる)
	_historyColor = ClipToAABB(_historyColor, _minColor, _maxColor);

	// ブレンド。
	// HDR のまま混ぜると、ジッターで明るい画素が入った瞬間に平均が大きく引っ張られ、
	// 細い手すりなどが毎フレーム震える。明るさを縮めた空間で混ぜて戻す
	float3 _current = _filtered / max(_filterWeight, 1e-5f);
	float3 _outColor = FromTAASpace(lerp(_historyColor, _current, 0.1f));

	// 出力
	g_outputTAA[_centerCoord] = float4(_outColor, 1);
}
