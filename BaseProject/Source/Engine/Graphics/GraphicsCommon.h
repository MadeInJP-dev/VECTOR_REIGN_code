#pragma once


#include "Engine/Graphics/Frame/MeshBufferAllocator/MeshAllocationHandle.h"

namespace Engine::Graphics
{
	// ==========================================================
	// モデルをどのパスへ流すか
	//
	// マテリアルの透明モード(Alpha)だけで振り分ける。
	//   Opaque / Mask -> Opaque キューのパス
	//   Blend         -> Transparent キューのパス
	//
	// どのPSで描くかはパス自身の持ち物(Pass::GetDefaultPSHandle)
	// ==========================================================
	enum class EGeometryQueue : uint8_t
	{
		None,			// モデルを受け取らないパス(ポストプロセスなど)
		Opaque,			// 不透明
		Transparent,	// 半透明
		Ground,			// 地形 : エフェクト用

		Count			// 合計数 : パスではない
	};
}

