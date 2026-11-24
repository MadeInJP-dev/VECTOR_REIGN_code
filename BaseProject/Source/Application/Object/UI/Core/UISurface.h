#pragma once

#include "Application/AppCommon.h"

namespace App::Object
{
	/// <summary>
	/// UI 全体の面に掛かるもの : 湾曲とスキャンライン
	///
	/// 置き場所(位置・大きさ・回転・倍率・Z順)と色は土台の SpriteObject が持つ。
	/// ここは UI にしか無い、飾りも含めた UI 全体へ一度に掛ける見た目の設定だけを持つ。
	///
	/// 保存は UIBase::Archive が行う(置き場所の項目と1つの区切りに並んでいるため、ここでは持たない)
	/// </summary>
	struct UISurface
	{
		// 湾曲(飾りも含めてこのUI全体を「1つの円」に巻き付ける)
		//
		// 置き場所の pixelSize の幅がちょうど開き角ぶんの弧になるよう巻き付ける。
		// 弧の長さは元の幅のままなので、曲げるほど見た目の横幅(弦)は狭くなり、文字も伸びない。
		// 縦の中心線(ピボットの高さ)が円周に乗り、それより下は内側・上は外側になる。
		// 枠と中身のように幅が違う飾りでも同じ円に乗る(ゲージの残量が枠から外れない)。
		// pixelSize が0だと曲がらない。
		// 曲げるUIは横に分割した板ポリで描かれる(UIData::IsCurved を見て切り替わる)
		Math::Vector2 curveCenter = {};			// 弧の頂点。pixelSize を -1..1 とした座標(x=横位置 / y=上下のずらし)
		float curveRadius = 1.0f;				// 巻き付ける角度の倍率(1で開き角そのまま。0も1として扱う)
		float curveAngle = 0.0f;				// 開き角(ラジアン)。pixelSize の幅がこの角度の弧になる。0で曲げない。正で山なり、負で谷

		// スキャンライン(ScanLinePass)を掛けるか。飾りも含めてこのUI全体に効く。
		// パイプラインで UIPass の ScanLineMask を ScanLinePass の Mask へ繋いでおく必要がある
		bool isScanLine = false;

		//==================================================================================

		/// <summary>
		/// 湾曲とスキャンラインの編集欄を出す(エディター用)
		/// </summary>
		/// <param name="a_width">巻き付ける幅(px)。置き場所の pixelSize.x。円の半径と端の反りを出すのに使う</param>
		void DrawInspector(float a_width);
	};
}
