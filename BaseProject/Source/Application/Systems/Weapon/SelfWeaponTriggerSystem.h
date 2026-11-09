#pragma once

#include "Engine/ECS/System/ISystem.h"

namespace App::System
{
	// 本体が武器を兼ねているキャラ(銃を子として持たず、自分に武器の部品がある敵など)の
	// 引き金を、自分の ActionIntentComponent から自分の WeaponTriggerComponent へ渡すシステム。
	// 武器が子エンティティの場合に配信する AttachmentDispatchSystem と対になる。
	class SelfWeaponTriggerSystem : public Engine::ECS::ISystem
	{
	public:

		void Init(Engine::ECS::World& a_world) override;
	};
}
