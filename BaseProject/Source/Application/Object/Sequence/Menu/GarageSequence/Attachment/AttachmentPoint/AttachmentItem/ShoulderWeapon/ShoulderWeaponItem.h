#pragma once

#include "Application/Object/Sequence/Menu/GarageSequence/Attachment/AttachmentPoint/AttachmentItem/AttachmentItemBase.h"

namespace App::Object::Garage
{
	//======================================================================================
	// 肩に付ける武器(ミサイル)のアタッチメント
	//
	// 性能 : 1発の攻撃力 / 一斉射の数 / 一斉射のダメージ / 弾速 / 次の一斉射までの時間(小さいほどよい)。
	// 肩に付く武器は MissileStateComponent を持つプレハブ
	//======================================================================================
	class ShoulderWeaponItem final : public AttachmentItemBase
	{
	public:

		/// <summary>
		/// 性能の項目名
		/// </summary>
		/// <param name="a_row">項目の番号</param>
		/// <returns>項目名。範囲外なら空</returns>
		const char* GetStatLabel(size_t a_row) const override;

		/// <summary>
		/// 値が小さいほどよい項目か(再装填の時間)
		/// </summary>
		/// <param name="a_row">項目の番号</param>
		/// <returns>小さいほどよいなら true</returns>
		bool IsLowerBetterStat(size_t a_row) const override;

	protected:

		/// <summary>
		/// プレハブが肩の武器(MissileStateComponent を持つ)か
		/// </summary>
		/// <param name="a_world">コンポーネントの型番号を引くワールド</param>
		/// <param name="a_prefab">読んだプレハブ</param>
		/// <returns>肩の武器なら true</returns>
		bool IsMatchPrefab(Engine::ECS::World& a_world, const Engine::Resource::Prefab& a_prefab) const override;

		/// <summary>
		/// プレハブの中身から性能を引く
		/// </summary>
		/// <param name="a_context">オブジェクトの文脈(ワールドを引く)</param>
		/// <param name="a_prefab">読んだプレハブ</param>
		/// <returns>性能</returns>
		AttachmentStats BuildStats(Engine::GameObject::ObjectContext& a_context, const Engine::Resource::Prefab& a_prefab) const override;

		/// <summary>
		/// 種類の名前
		/// </summary>
		/// <returns>"Shoulder"</returns>
		const char* GetKindName() const override { return "Shoulder"; }
	};
}
