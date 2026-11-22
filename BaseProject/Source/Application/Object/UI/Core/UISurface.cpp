#include "UISurface.h"

#include "Engine/EditorField/EditorField.h"

namespace App::Object
{
	//======================================================================================
	// インスペクター
	//======================================================================================
	void UISurface::DrawInspector(float a_width)
	{
		// 湾曲オプション
		// 置き場所の PixelSize の幅を、開き角ぶんの円弧へ巻き付ける(弧の長さは幅のまま)。
		// 幅0だと曲がらない
		Engine::EditorField::Field("CurveAngle", curveAngle, 0.01f, -3.0f, 3.0f);
		Engine::EditorField::Tooltip("開き角(ラジアン)。PixelSize の幅がこの角度の円弧になる\n0で曲げない / 正で山なり・負で谷");
		Engine::EditorField::Field("CurveRadius", curveRadius, 0.01f, 0.0f, 4.0f);
		Engine::EditorField::Tooltip("巻き付ける角度の倍率。1で開き角そのまま(0も1として扱う)");
		Engine::EditorField::Field("CurveCenter", curveCenter, 0.01f);
		Engine::EditorField::Tooltip("弧の頂点。PixelSizeを-1..1とした座標(x=横位置 / y=上下のずらし)");

		// 円の半径と、端がどれだけ下がるかを出しておく : 角度だけだと効き具合が読めない
		//   半径 R = 幅 / 角度、端の反り = R * (1 - cos(角度 / 2))
		if (curveAngle != 0.0f && a_width > 0.0f)
		{
			const float _depth = (curveRadius > 0.0f) ? curveRadius : 1.0f;
			const float _angle = curveAngle * _depth;
			const float _radius = a_width / _angle;
			const float _sag = _radius * (1.0f - std::cos(_angle * 0.5f));
			Engine::EditorField::Value("円の半径", "%.1f px", std::abs(_radius));
			Engine::EditorField::Value("端の反り", "%.1f px", _sag);
		}

		Engine::EditorField::Line();

		// ポストプロセス
		Engine::EditorField::Field("ScanLine", isScanLine);
		Engine::EditorField::Tooltip("スキャンラインを掛ける。UIPass の ScanLineMask を ScanLinePass の Mask へ繋いだパイプラインで効く");
	}
}
