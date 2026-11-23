//==========================================================================================
//
// GTAOCS
//
// GTAO(Ground Truth Ambient Occlusion)で、画面の深度と法線から環境光の遮蔽を求める。
// 出力は 1 = 遮蔽なし / 0 = 完全に遮蔽。
//
// ※ 処理(CSMain の中身)はまだ無い。入力と出力だけをそろえた状態
//
//------------------------------------------------------------------------------------------
// 入力の約束事(このエンジンの GBuffer とカメラ)
//
//   深度   : 0 = 手前 / 1 = 奥(リバース Z ではない)。何も描かれていない(空)は 1
//   法線   : ワールド空間を八面体で 2 成分に詰めたもの(rg)。DecsodeNormal で戻す
//            ビュー空間で使うなら mul(n, (float3x3)g_camera.view) で移す
//   行列   : 行ベクトル × 行列(mul(v, M))
//   ビュー : 左手系。カメラの前が +Z
//   ジッター : proj / invProj / invViewProj には TAA の揺らしが入っている
//              (深度も揺らしたまま描かれているので、戻すときは同じ行列を使えばずれない)
//
//==========================================================================================
#include "../../../Common/RootSignatureLayout.hlsli"
#include "../../../Common/Math/CalcNormal.hlsli"
#include "../../../Common/Math/Hash.hlsli"
#include "../../../Common/RootParameters/CameraData.hlsli"
#include "../../../Common/RootParameters/GTAOOptionData.hlsli"

//==========================================================================================
// ルートパラメーター
//
//   0 : CBV(b0)            カメラ
//   1 : CBV(b1)            GTAO の調整値
//   2 : SRVの番号(t0-t1) 深度 / 法線(レンダーグラフが張る)
//   3 : UAVの番号(u0)    AO(レンダーグラフが張る)
//
// サンプラーは端をクランプする線形(画面外を拾って反対側の深度が回り込まないように)
//==========================================================================================
#define GTAO_ROOT_SIG \
"RootFlags(CBV_SRV_UAV_HEAP_DIRECTLY_INDEXED)," \
"CBV(b0, visibility = SHADER_VISIBILITY_ALL)," \
"CBV(b1, visibility = SHADER_VISIBILITY_ALL)," \
"RootConstants(num32BitConstants=2, b100)," \
"RootConstants(num32BitConstants=1, b101)," \
RS_STATIC_SAMPLER_CLAMP

cbuffer CBCamera : register(b0)
{
	CameraData g_camera;
}

cbuffer CBGTAOOption : register(b1)
{
	GTAOOptionData g_gtao;
}

// SRVの番号(ResourceDescriptorHeap の添字)。ルート定数で届く
cbuffer PassDescriptorIndex0 : register(b100)
{
	uint g_depthTexIndex;
	uint g_normalTexIndex;
}

Texture2D<float> Get_depthTex() { Texture2D<float> _r = ResourceDescriptorHeap[g_depthTexIndex]; return _r; }		// 深度
#define g_depthTex Get_depthTex()
Texture2D Get_normalTex() { Texture2D _r = ResourceDescriptorHeap[g_normalTexIndex]; return _r; }					// 法線(rg = 八面体で詰めたワールド法線)
#define g_normalTex Get_normalTex()

// UAVの番号(ResourceDescriptorHeap の添字)。ルート定数で届く
cbuffer PassDescriptorIndex1 : register(b101)
{
	uint g_outputIndex;
}

RWTexture2D<float> Get_output() { RWTexture2D<float> _r = ResourceDescriptorHeap[g_outputIndex]; return _r; }		// AO(R8_UNORM / R16_FLOAT などの1成分を想定)
#define g_output Get_output()

SamplerState g_samp : register(s0);

// ヘルパー関数 : 上で宣言した g_camera を使うので、必ずこの位置で読むこと
#include "../../../Common/Math/Transform.hlsli"


// 深度から視点空間位置を復元
//
// DepthBufferに格納されているのは深度値なのでそれを視点空間の位置にもどす
float3 ReconstructViewPosition(float2 a_uv,float a_depth)
{
	float2 _ndc = a_uv * 2.0f - 1.0f;

	_ndc.y = -_ndc.y;

	float4 _clipPos = float4(_ndc, a_depth, 1.0f);				// クリップ空間の座標
	float4 _viewPos = mul(g_camera.invProj, _clipPos);		// ビュー空間に戻す

	// カメラとの距離に応じて.wが変化するため.wで割って、本来の座標を出す
	return _viewPos.xyz / _viewPos.w;
}

// スクリーン上の半径を計算
// ワールド空間の半径をピクセル半径に変換
// 探索する範囲がビュー空間なため、カメラとの距離でピクセル上での半径が変化する。その変化量を計算
float CaluculateRadiusPixels(
	float3 a_centerPos,			// ビュー空間上の座標
	uint a_screeenHeight		// スクリーン上の高さ
)
{
	// ビュー空間の深度を取得
	float _viewDepth = max(a_centerPos.z,0.00001f);

	// ビュー空間の半径をピクセル半径に変換
	float _pixelRadius = g_gtao.radius / _viewDepth * (float)a_screeenHeight / 2.0f * g_camera.proj[1][1];

	// 最大ピクセル半径で制限
	// 探索範囲を制限して、計算負荷や不自然な遮蔽を抑える
	return clamp(_pixelRadius,0.0f,g_gtao.radiusMaxPx);
}

// サンプル１点から Horizon Cosine を求める
float CalcHorizonCosine(float3 a_centerPos,float3 a_samplePos)
{
	// 中心位置からカメラへ向かう方向
	float3 _viewDir = normalize(-a_centerPos);

	// 中心位置からサンプル位置へ向かう方向
	float3 _delta = a_samplePos - a_centerPos;

	// サンプルまでの距離の２乗
	float _distanceSq = dot(_delta,_delta);

	// 距離がほぼ0なら無効値を返す
	if(_distanceSq < 0.00000001f)
	{
		return -1.0f;
	}

	// サンプル方向と視線方向のコサイン
	return dot(_delta,_viewDir) * rsqrt(_distanceSq);
}

// スライス平面の法線を計算
float3 CalculateSliceNormal(
    float2 a_uv,
    float2 a_direction,
    uint a_screenWidth,
    uint a_screenHeight
)
{
    // ピクセル方向をUV方向に変換
    float2 _offsetUV = a_direction / float2(a_screenWidth, a_screenHeight);

    // 深度1.0の位置からView空間の視線方向を取得
    float3 _ray0 = normalize(ReconstructViewPosition(a_uv, 1.0f));
    float3 _ray1 = normalize(ReconstructViewPosition(a_uv + _offsetUV, 1.0f));

    // 2本の視線からスライス平面の法線を計算
    return normalize(cross(_ray0, _ray1));
}


// スライス方向の Horizon を探索
// 特定のピクセルを中心として周囲の深度を調べてどの程度の高さに射影物が存在するかを角度で求める。
// この際の角度に線を伸ばしていることから地平線を求めているように見えるため Horizon
float2 SearchHorizon(
	float2 a_uv,				// 中心のピクセルのUV座標
	float3 a_centerPos,			// 中心ピクセルのビュー空間座標
	float2 a_direction,			// 探索するスクリーン上の方向
	float a_radiusPixels,		// 探索半径
	uint a_screenWidth,			// 画面幅
	uint a_screenHeight			// 画面高さ
)
{
	// x = -方向、y = +方向
    float2 _horizon = float2(0.0f, 0.0f);

    for (int _side = -1; _side <= 1; _side += 2)
    {
        float2 _direction = a_direction * _side;

        // 視線方向との内積の最大値
        float _currentHorizonCos = 0.0f;

        for (uint _step = 1; _step <= g_gtao.stepCount; ++_step)
        {
            // 探索半径に対するサンプル位置
            float _stepRatio = (float)_step / (float)g_gtao.stepCount;

            float _pixelOffset = a_radiusPixels * _stepRatio;

            // ピクセル方向からUV方向へ変換
            float2 _sampleUV = a_uv +
                _direction * _pixelOffset /
                float2(a_screenWidth, a_screenHeight);

            // 画面外のサンプルは無視
            if (any(_sampleUV < 0.0f) || any(_sampleUV > 1.0f))
            {
                continue;
            }

            // 深度を取得
            float _sampleDepth = g_depthTex.SampleLevel(g_samp, _sampleUV, 0);

            // 背景は無視
            if (_sampleDepth >= 1.0f)
            {
                continue;
            }

            // サンプル位置をView空間に復元
            float3 _samplePos = ReconstructViewPosition(_sampleUV, _sampleDepth);

			// ホライゾンCosを求める
			float _horizonCos = CalcHorizonCosine(a_centerPos,_samplePos);

			// 最大値を保存
            _currentHorizonCos = max(_currentHorizonCos,max(_horizonCos, 0.0f));
        }

        // 内積から角度へ変換
        float _currentHorizon = acos(clamp(_currentHorizonCos, -1.0f, 1.0f));

		// 左右に分けて入れる
        if (_side < 0)
		{
			_horizon.x = _currentHorizon;
		}
        else
		{
			_horizon.y = _currentHorizon;
		}
    }

    return _horizon;
}

// Horizon Angleから可視率を積分
float IntegrateVisibility(
	float2 a_horizon,			// SerchHorizonの戻り値
    float3 a_normal,			// 中心ピクセルのビュー空間法線
    float3 a_viewDir,			// 中心からカメラへ向かう単位ベクトル
    float3 a_sliceNormal		// スライス平面の法線
)
{
	float3 _projectedNormal = a_normal - a_sliceNormal * dot(a_normal, a_sliceNormal);
	float _normalLength = length(_projectedNormal);

	// 射影法線の長さがほぼ0なら積分できない
	if (_normalLength < 0.0001f) return 0.0f;

	// 射影法線を正規化
	float3 _normalDir = _projectedNormal / _normalLength;

	// γを求める
	float _gamma = acos(clamp(dot(_normalDir,a_viewDir),-1.0f,1.0f));

	// Horizon 角度を取り出す
	float _theta1 = a_horizon.x;
	float _theta2 = a_horizon.y;

	// スライス内の Visibilityを解析的に積分する
	float _integral1 =
		-cos(2.0f * _theta1 - _gamma)
		+ cos(_gamma)
		+ 2.0f * _theta1 * sin(_gamma);

	float _integral2 =
		-cos(2.0f * _theta2 - _gamma)
		+ cos(_gamma)
		+ 2.0f * _theta2 * sin(_gamma);

	float _aHat = 0.25f * (_integral1 + _integral2);

	// 射影法線の長さを掛ける
	float _visibility = _normalLength * _aHat; // これが１スライス分の Visibility への寄与
	return _visibility;

}

// GTAOのメイン処理
float CaluculateGTAO(
    float2 a_uv,
    float a_depth,
    float3 a_normal,
    uint a_screenWidth,
    uint a_screenHeight
)
{
    // 中心ピクセルのView空間座標
    float3 _centerPos =
        ReconstructViewPosition(a_uv, a_depth);

    // 中心からカメラへ向かう方向
    float3 _viewDir = normalize(-_centerPos);

    // 探索半径をピクセル単位に変換
    float _radiusPixels = CaluculateRadiusPixels(
        _centerPos,
        a_screenHeight
    );

    // スライスごとの可視率の合計
    float _visibilitySum = 0.0f;

    // スライスごとに処理
    for (uint _slice = 0; _slice < g_gtao.sliceCount; ++_slice)
    {
        // スライス角度
        float _phi = PI / g_gtao.sliceCount *
            ((float)_slice + 0.5f);

        // 画面上の探索方向
        float2 _direction = float2(
            cos(_phi),
            sin(_phi)
        );

        // スライス平面の法線
        float3 _sliceNormal = CalculateSliceNormal(
            a_uv,
            _direction,
            a_screenWidth,
            a_screenHeight
        );

        // Horizonを探索
        float2 _horizon = SearchHorizon(
            a_uv,
            _centerPos,
            _direction,
            _radiusPixels,
            a_screenWidth,
            a_screenHeight
        );

        // スライス内の可視率を積分
        float _visibility = IntegrateVisibility(
            _horizon,
            a_normal,
            _viewDir,
            _sliceNormal
        );

        _visibilitySum += _visibility;
    }

    // スライス数で平均
    return _visibilitySum / max((float)g_gtao.sliceCount, 1.0f);
}

[RootSignature(GTAO_ROOT_SIG)]

[numthreads(8, 8, 1)]
void CSMain(uint3 DTid : SV_DispatchThreadID)
{
	uint _width, _height;
	g_output.GetDimensions(_width, _height);

	// 画面外ならリターン
	if (DTid.x >= _width || DTid.y >= _height) return;

	int2 _coord = int2(DTid.xy);								// ピクセルの座標
	float2 _uv = (_coord + 0.5f) / float2(_width, _height);		// 0～1に直す
	
	float _depth = g_depthTex.Load(int3(_coord, 0));													// 深度値取得

	if (_depth >= 1.0f)
	{
		g_output[_coord] = 1.0f;
		return;
	}
	
	float3 _normal = normalize(mul(DecsodeNormal(g_normalTex.Load(int3(_coord, 0)).xy).xyz, (float3x3)g_camera.view)); // 法線取得

	// 遮蔽物から見えている割合、可視化率を求める
	float _visibility = CaluculateGTAO(
		_uv,
		_depth,
		_normal,
		_width,
		_height
	);

	// 遮蔽率に変換
	float _ao = 1.0f - _visibility;
	_ao = pow(saturate(_ao), g_gtao.intensity);

	g_output[_coord] = saturate(_ao);
	
}
