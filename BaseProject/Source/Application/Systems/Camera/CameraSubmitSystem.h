#pragma once

#include "Application/ECS/ISystem/APPISystem.h"

namespace App::System
{
	//==========================================================================================
	// CameraSubmitSystem
	//
	// カメラを GraphicsEngine へ送る。
	//   ・メインカメラ1台 : ビュー/射影行列と画面効果(ピント・ラジアルブラー・魚眼)を SceneView へ
	//   ・描画構成(RenderingPipelineAsset)を持つカメラ全部 : CameraPipelines へ
	//                       (画面へ出ないサブカメラ・モニター用カメラも含む)
	//   ・読み込んだカメラの pipelineGUID から描画構成のハンドルを取り直す(PostDeserialize)
	//
	// 以前は CamSetShaderSystem / CameraPipelineSubmitSystem / CameraPipelineFixupSystem の3つだった。
	// バックバッファへ出すのはまだ SceneView 側の経路なので、全パスの移植が済むまで2つの送り先が並走する。
	//==========================================================================================
	class CameraSubmitSystem : public App::ECS::APPISystem
	{
	public:

		void Init(App::ECS::APPWorld& a_world) override;
	};
}
