#pragma once

#include "Engine/EditorField/EditorField.h"
#include "Application/Components/Weapon/Shoulder/MissileLockComponent.h"

namespace App::Component
{
	//==========================================================================================
	// MissileLockSoundComponent
	//
	// ミサイルのロック音(「ピピッ」)。MissileLockComponent と同じエンティティ(機体)に付ける。
	//
	// ・ロックが増えたぶんだけ間を置いて順に鳴らす。同じフレームに何機ロックしても
	//   1回に潰れないよう、数えておいて interval 秒ごとに鳴らす。
	//   まとめて増えても鳴らし続けないよう、溜める数は maxPending で頭打ちにする。
	// ・撃った・やめたときは残りを捨てる。
	// ・鳴らすのは MissileSoundSystem。自分の機体の音なので 2D で鳴らす。
	//==========================================================================================
	struct MissileLockSoundComponent
	{
		// ---- 設定(保存される) ----
		Core::GUID soundGUID = Core::DEFAULT_GUID;
		float volume     = 0.7f;
		float interval   = 0.18f;	// 続けて鳴らす間隔(秒)。音の長さより少し長く
		int   maxPending = 4;		// 溜めておける回数

		// ---- ランタイム(保存しない) ----
		int   lastLockCount[MissileLockComponent::SIDE_COUNT] = {};	// 前フレームのロック数(肩ごと)
		int   pending = 0;			// これから鳴らす回数
		float timer   = 0.0f;		// 次に鳴らせるまで(秒)
	};
}

template<>
struct Engine::ECS::ComponentTraits<App::Component::MissileLockSoundComponent>
{
	static void Archive(Engine::Persistence::Archive& a_ar, void* a_pData)
	{
		App::Component::MissileLockSoundComponent& _comp = Engine::EditorField::RefValue<App::Component::MissileLockSoundComponent>(a_pData);
		a_ar.GUIDField("soundGUID", _comp.soundGUID);
		a_ar.Field("volume", _comp.volume);
		a_ar.Field("interval", _comp.interval);
		a_ar.Field("maxPending", _comp.maxPending);
	}

	static void Edit(CompEditContext& a_context)
	{
		App::Component::MissileLockSoundComponent& _comp = Engine::EditorField::RefValue<App::Component::MissileLockSoundComponent>(a_context.pData);
		Engine::EditorField::Field("Volume", _comp.volume, 0.01f, 0.0f, 1.0f);
		Engine::EditorField::Field("Interval", _comp.interval, 0.01f, 0.0f, 2.0f);
		Engine::EditorField::Field("MaxPending", _comp.maxPending, 1.0f, 1, 16);
	}
};
