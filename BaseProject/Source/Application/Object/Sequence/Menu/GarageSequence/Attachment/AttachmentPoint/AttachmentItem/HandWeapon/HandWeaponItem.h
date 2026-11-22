#pragma once

#include "Application/Object/Sequence/Menu/GarageSequence/Attachment/AttachmentPoint/AttachmentItem/AttachmentItemBase.h"

namespace App::Object::Garage
{
	//======================================================================================
	// 手に持つ武器のアタッチメント
	//
	// 性能 : 攻撃力 / 毎秒の発射数 / 毎秒のダメージ / 弾速 / 熱(弾倉)が尽きるまでの発射数。
	// 手に付く武器は WeaponStateComponent を持つプレハブ
	//======================================================================================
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

		/// <summary>
		/// プレハブが手の武器(WeaponStateComponent を持つ)か
		/// </summary>
		/// <param name="a_world">コンポーネントの型番号を引くワールド</param>
		/// <param name="a_prefab">読んだプレハブ</param>
		/// <returns>手の武器なら true</returns>
		bool IsMatchPrefab(Engine::ECS::World& a_world, const Engine::Resource::Prefab& a_prefab) const override;

		/// <summary>
		/// プレハブの中身から性能を引く
		/// </summary>
		/// <param name="a_context">オブジェクトの文脈(ワールドとリソースを引く)</param>
		/// <param name="a_prefab">読んだプレハブ</param>
		/// <returns>性能</returns>
		AttachmentStats BuildStats(Engine::GameObject::ObjectContext& a_context, const Engine::Resource::Prefab& a_prefab) const override;

		/// <summary>
		/// 種類の名前
		/// </summary>
		/// <returns>"Hand"</returns>
		const char* GetKindName() const override { return "Hand"; }
	};
}
