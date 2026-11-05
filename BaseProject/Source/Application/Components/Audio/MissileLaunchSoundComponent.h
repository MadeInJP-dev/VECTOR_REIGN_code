#pragma once

#include "Engine/EditorField/EditorField.h"

namespace App::Component
{
	//==========================================================================================
	// MissileLaunchSoundComponent
	//
	// ミサイルの発射音。MissileFireComponent と同じエンティティ(肩の武器)に付ける。
	//
	// ・撃った1発ごとに鳴らし、前の音を切らずに重ねる。一斉射が連なって聞こえる。
	// ・発数の多い武器は1発あたりの volume を小さくすること。
	// ・鳴らすのは MissileSoundSystem。自分の機体の音なので 2D で鳴らす。
	//==========================================================================================
	struct MissileLaunchSoundComponent
	{
		// ---- 設定(保存される) ----
		Core::GUID soundGUID = Core::DEFAULT_GUID;
		float volume = 0.5f;

		// ---- ランタイム(保存しない) ----
		int lastFireCount = 0;		// 前フレームまでに撃った数
	};
}

template<>
struct Engine::ECS::ComponentTraits<App::Component::MissileLaunchSoundComponent>
{
	static void Archive(Engine::Persistence::Archive& a_ar, void* a_pData)
	{
		App::Component::MissileLaunchSoundComponent& _comp = Engine::EditorField::RefValue<App::Component::MissileLaunchSoundComponent>(a_pData);
		a_ar.GUIDField("soundGUID", _comp.soundGUID);
		a_ar.Field("volume", _comp.volume);
	}

	static void Edit(CompEditContext& a_context)
	{
		App::Component::MissileLaunchSoundComponent& _comp = Engine::EditorField::RefValue<App::Component::MissileLaunchSoundComponent>(a_context.pData);
		Engine::EditorField::Field("Volume", _comp.volume, 0.01f, 0.0f, 1.0f);
	}
};
