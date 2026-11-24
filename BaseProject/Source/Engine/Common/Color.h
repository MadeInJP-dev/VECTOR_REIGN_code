#pragma once

// EngineCommon.h ではこちらが先に読まれるので、自分で引いておく
#include "Core/Math/Color.h"

namespace Engine
{
	/// <summary>よく使う色の定数(リニア RGBA)。色の定数はここにだけ置く</summary>
	namespace Color
	{
		constexpr Math::Color BLACK	= { 0.0f,0.0f,0.0f,1.0f };
		constexpr Math::Color WHITE	= { 1.0f,1.0f,1.0f,1.0f };
		constexpr Math::Color RED		= { 1.0f,0.0f,0.0f,1.0f };
		constexpr Math::Color GREEN	= { 0.0f,1.0f,0.0f,1.0f };
		constexpr Math::Color BLUE	= { 0.0f,0.0f,1.0f,1.0f };
	}

	/// <summary>テクスチャの既定値に使う色(0〜255)</summary>
	namespace TexColor
	{
		constexpr Math::Color WHITE		= {255,255,255,255};
		constexpr Math::Color BLACK		= {0,0,0,255};
		constexpr Math::Color NORMAL	= {128,128,255,255};
		constexpr Math::Color ORM		= {0,255,255,255};
	}
}