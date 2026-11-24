#pragma once

namespace App::WorldResource
{
	/// <summary>
	/// 映しているカメラを揺らす依頼と、揺れの今の値。
	///
	/// 頼む側(今は WeaponRecoilSystem が撃つたび)が AddTrauma / AddKick で足し、
	/// CameraShakeSystem が毎フレーム減らしながら shakeMat を作る。
	/// CameraSubmitSystem がメインカメラの行列へ shakeMat を掛けて描画へ送る。
	///
	/// ・揺らすのは描画へ送る行列だけ。カメラのコンポーネントの行列は書き換えないので、
	///   狙点(AimTargetSystem)や音の聞き手は揺れない(弾は揺れに関係なく狙った所へ飛ぶ)。
	/// ・強さにはユーザー設定の「画面の揺れ(%)」が掛かる(CameraShakeSystem)。
	/// </summary>
	struct CameraShakeResource
	{
		//--------------------------------------------------------------------------
		// 依頼(頼む側が足す)
		//--------------------------------------------------------------------------
		float trauma = 0.0f;	// 揺れの元(0〜1)。時間で減る
		float kick = 0.0f;		// 視点の跳ね上げ(度)。時間で戻る

		//--------------------------------------------------------------------------
		// 見た目の調整値
		//--------------------------------------------------------------------------
		float maxAngle = 0.9f;		// trauma 1 での回転の振れ幅(度)
		float maxOffset = 0.06f;	// trauma 1 での位置の振れ幅(m)
		float frequency = 24.0f;	// 揺れの速さ(回/秒)
		float traumaDecay = 4.0f;	// trauma が1秒で減る量
		float kickReturn = 12.0f;	// 跳ね上げが戻る速さ(1/秒。大きいほど早く戻る)

		//--------------------------------------------------------------------------
		// 上限
		//
		// 両手の武器を同時に撃つと、1発ごとの量が倍の速さで足される。
		// 武器ごとの値を小さくするだけでは重なったときに強くなりすぎるので、ここで頭打ちにする
		//--------------------------------------------------------------------------
		float maxTrauma = 0.3f;		// 揺れの元の上限(0〜1)。回転は maxAngle × これ、位置は maxOffset × これまで
		float maxKick = 0.8f;		// 跳ね上げの上限(度)

		//--------------------------------------------------------------------------
		// 実行中(CameraShakeSystem が書く)
		//--------------------------------------------------------------------------
		float time = 0.0f;									// 揺れの位相を進める時計
		Math::Matrix shakeMat = Math::Matrix::Identity();		// カメラのワールド行列の前に掛ける(カメラのローカル)

		void AddTrauma(float a_value) { trauma = std::clamp(trauma + a_value, 0.0f, std::clamp(maxTrauma, 0.0f, 1.0f)); }
		void AddKick(float a_degree) { kick = std::clamp(kick + a_degree, 0.0f, maxKick); }

		/// <summary>カメラのワールド行列へ揺れを掛ける</summary>
		Math::Matrix Apply(const Math::Matrix& a_cameraMat) const { return shakeMat * a_cameraMat; }
	};
}
