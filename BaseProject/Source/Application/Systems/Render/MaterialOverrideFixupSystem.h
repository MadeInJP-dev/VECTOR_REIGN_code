#pragma once

#include "Application/ECS/ISystem/APPISystem.h"

namespace App::System
{
	//==========================================================================================
	// MaterialOverrideFixupSystem
	//
	// MaterialOverrideComponent の保存値(枠とマテリアルの GUID)から、描画に渡すハンドルを引く。
	// 読み込みは待たない(ModelFixupSystem と同じ)。届くまでは、描画がモデルの枠のマテリアルで描く
	//==========================================================================================
	class MaterialOverrideFixupSystem : public App::ECS::APPISystem
	{
	public:

		/// <summary>
		/// 読み込み直後(PostDeserialize)のタスクを登録する
		/// </summary>
		/// <param name="a_world">ワールド</param>
		void Init(App::ECS::APPWorld& a_world) override;
	};
}
