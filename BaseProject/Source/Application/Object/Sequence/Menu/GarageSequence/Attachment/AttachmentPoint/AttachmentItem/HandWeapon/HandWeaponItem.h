#pragma once

#include "Application/Object/Sequence/Menu/GarageSequence/Attachment/AttachmentPoint/AttachmentItem/AttachmentItemBase.h"

namespace App::Object::Garage
{
	/// <summary>
	/// 手に持つ武器のアタッチメント
	///
	/// 性能 : 攻撃力 / 毎秒の発射数 / 毎秒のダメージ / 弾速 / 熱(弾倉)が尽きるまでの発射数。
	/// 手に付く武器は WeaponStateComponent を持つプレハブ
	/// </summary>
	class HandWeaponItem final : public AttachmentItemBase
	{
	public:

		/// <summary>
		/// 性能の項目名
		/// </summary>
		/// <param name="a_row">項目の番号</param>
		/// <returns>項目名。範囲外なら空</returns>
		const char* GetStatLabel(size_t a_row) const override;

	protected:

		// プレハブが手の武器(WeaponStateComponent を持つ)か
		// 戻り値 : 手の武器なら true
		bool IsMatchPrefab(Engine::ECS::World& a_world, const Engine::Resource::Prefab& a_prefab) const override;

		// プレハブの中身から性能を引く
		AttachmentStats BuildStats(Engine::GameObject::ObjectContext& a_context, const Engine::Resource::Prefab& a_prefab) const override;

		// 種類の名前
		const char* GetKindName() const override { return "Hand"; }
	};
}
