#pragma once

#include "Engine/ECS/ECSCommon.h"	// Entity と INVALID_ENTITY

namespace Engine::ECS
{
	class World;
}

namespace App::Object::Garage
{
	//======================================================================================
	// ガレージで武器を付け替えるときの動き
	//
	// 古い武器は下へ抜けながら縮んで消え、新しい武器は上から降りてきて、少し行き過ぎて戻るように収まる。
	// どちらも取り付け口の子のまま、ローカルの位置と大きさだけを動かす(取り付け口はノードを追うので、
	// 武器のローカルを書いても上書きされない)。ずらす向きはワールドの上下で決め、親の向きで戻して使う。
	//
	// ・動きは1つずつ。動いている最中に次を始めたら、今の動きは終わった形にしてから始める。
	// ・古い武器を消すのはここ(PlayerSpawner::ReplaceWeapon から受け取ったもの)。
	// ・GameObject の更新から呼ぶ。書いた位置が行列に入るのは次の ECS の更新
	//======================================================================================
	class WeaponSwapMotion final
	{
	public:

		/// <summary>
		/// 付け替えの動きを始める
		/// </summary>
		/// <param name="a_world">ワールド</param>
		/// <param name="a_mountEntity">取り付け口(武器の親。ずらす向きを親の向きで戻すのに使う)</param>
		/// <param name="a_oldWeapon">外す武器(INVALID なら無し)。動きの終わりに解放予約する</param>
		/// <param name="a_newWeapon">付けた武器(INVALID なら無し)</param>
		void Begin(Engine::ECS::World& a_world, Engine::ECS::Entity a_mountEntity, Engine::ECS::Entity a_oldWeapon, Engine::ECS::Entity a_newWeapon);

		/// <summary>
		/// 動きを進める
		/// </summary>
		/// <param name="a_world">ワールド</param>
		/// <param name="a_dt">経過時間(秒)</param>
		void Tick(Engine::ECS::World& a_world, float a_dt);

		/// <summary>
		/// 動きを終わった形にする : 外す武器を解放予約し、付けた武器を元の位置と大きさへ戻す
		/// </summary>
		/// <param name="a_world">ワールド</param>
		void Finish(Engine::ECS::World& a_world);

		/// <summary>
		/// 動いている最中か
		/// </summary>
		/// <returns>動いていれば true</returns>
		bool IsPlaying() const { return m_isPlaying; }

	private:

		/// <summary>
		/// 1本の武器を、元の位置からのずらしと大きさで置く
		/// </summary>
		/// <param name="a_world">ワールド</param>
		/// <param name="a_entity">武器</param>
		/// <param name="a_basePos">元のローカル位置</param>
		/// <param name="a_baseScale">元のローカルの大きさ</param>
		/// <param name="a_offsetRate">ずらしの割合(1 で m_localOffset ぶん)</param>
		/// <param name="a_scaleRate">大きさの割合(1 で元の大きさ)</param>
		void Place(Engine::ECS::World& a_world, Engine::ECS::Entity a_entity, const Math::Vector3& a_basePos, const Math::Vector3& a_baseScale, float a_offsetRate, float a_scaleRate) const;

	private:

		//-------------------------------------------------------------------
		// 状態(保存しない)
		//-------------------------------------------------------------------
		bool m_isPlaying = false;		// 動いている最中か
		float m_time = 0.0f;			// 始めてからの時間(秒)

		Engine::ECS::Entity m_oldWeapon = Engine::ECS::Limits::INVALID_ENTITY;	// 外す武器
		Engine::ECS::Entity m_newWeapon = Engine::ECS::Limits::INVALID_ENTITY;	// 付けた武器

		Math::Vector3 m_oldBasePos = {};						// 外す武器の元のローカル位置
		Math::Vector3 m_oldBaseScale = { 1.0f, 1.0f, 1.0f };	// 外す武器の元のローカルの大きさ
		Math::Vector3 m_newBasePos = {};						// 付けた武器の元のローカル位置
		Math::Vector3 m_newBaseScale = { 1.0f, 1.0f, 1.0f };	// 付けた武器の元のローカルの大きさ

		Math::Vector3 m_localOffset = {};	// ワールドの上向きのずらしを、親のローカルへ戻したもの
	};
}
