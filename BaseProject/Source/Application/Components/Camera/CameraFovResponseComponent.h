#pragma once

namespace App::Component
{
	//==========================================================================================
	// CameraFovResponseComponent
	//
	// 速さに応じて画角を広げる設定。カメラ本体に付ける。
	// 基準の画角(CameraParamComponent::fovY)は触らず、上乗せ分を fovBoost へ書く。
	//==========================================================================================
	struct CameraFovResponseComponent
	{
		float fovAddAtSpeed	= 22.0f;	// 全開(speed01 = 1)のときに足す画角(度)
		float fovRate		= 5.0f;		// 画角の追従レート
	};
}

template<>
struct Engine::ECS::ComponentTraits<App::Component::CameraFovResponseComponent>
{
	static void Archive(Engine::Persistence::Archive& a_ar, void* a_pData)
	{
		App::Component::CameraFovResponseComponent& _comp = Engine::EditorField::RefValue<App::Component::CameraFovResponseComponent>(a_pData);
		a_ar.Field("fovAddAtSpeed", _comp.fovAddAtSpeed);
		a_ar.Field("fovRate", _comp.fovRate);
	}

	static void Edit(CompEditContext& a_context)
	{
		App::Component::CameraFovResponseComponent& _comp = Engine::EditorField::RefValue<App::Component::CameraFovResponseComponent>(a_context.pData);

		Engine::EditorField::Field("FovAddAtSpeed", _comp.fovAddAtSpeed, 0.5f, 0.0f, 90.0f);
		Engine::EditorField::Field("FovRate", _comp.fovRate, 0.1f, 0.0f, 60.0f);
	}
};
