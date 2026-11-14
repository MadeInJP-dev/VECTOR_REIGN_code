#include "WeaponSwapMotion.h"

#include "Engine/ECS/World/World.h"

#include "Application/Components/Transform/LocalTransformComponent.h"
#include "Application/Components/Transform/WorldMatrixComponent.h"

//==========================================================================================
// WeaponSwapMotion
//
// 時間の流れ(秒)
//   0 〜 OUT_DURATION                       : 古い武器が下へ抜けながら縮む。終わったら解放予約
//   IN_DELAY 〜 IN_DELAY + IN_DURATION      : 新しい武器が上から降りて、行き過ぎて戻る
//==========================================================================================
namespace App::Object::Garage
{
	namespace
	{
		constexpr float OUT_DURATION = 0.16f;	// 古い武器が消えるまで
		constexpr float IN_DELAY = 0.06f;		// 新しい武器が動き出すまで(古い武器と少し重ねる)
		constexpr float IN_DURATION = 0.30f;	// 新しい武器が収まるまで
		constexpr float OFFSET_METER = 0.6f;	// ずらす長さ(ワールドの上下, m)
		constexpr float IN_SCALE_FROM = 0.4f;	// 新しい武器の出だしの大きさ
		constexpr float OUT_SCALE_TO = 0.05f;	// 古い武器の消える直前の大きさ(0 にすると行列が潰れる)

		// 行き過ぎて戻る(OutBack)の強さ
		constexpr float BACK = 1.70158f;

		/// <summary>
		/// 行き過ぎて戻る曲線(0 → 1。途中で 1 を少し越える)
		/// </summary>
		/// <param name="a_t">進み具合(0〜1)</param>
		/// <returns>曲線の値</returns>
		float EaseOutBack(float a_t)
		{
			const float _u = a_t - 1.0f;
			return 1.0f + (BACK + 1.0f) * _u * _u * _u + BACK * _u * _u;
		}

		/// <summary>
		/// だんだん速くなる曲線(0 → 1)
		/// </summary>
		/// <param name="a_t">進み具合(0〜1)</param>
		/// <returns>曲線の値</returns>
		float EaseInQuad(float a_t)
		{
			return a_t * a_t;
		}
	}

	//======================================================================================
	// 始める
	//======================================================================================
	void WeaponSwapMotion::Begin(Engine::ECS::World& a_world, Engine::ECS::Entity a_mountEntity, Engine::ECS::Entity a_oldWeapon, Engine::ECS::Entity a_newWeapon)
	{
		// 動いている最中なら、今の動きを終わった形にしてから
		Finish(a_world);

		m_oldWeapon = a_world.IsAliveEntity(a_oldWeapon) ? a_oldWeapon : Engine::ECS::Limits::INVALID_ENTITY;
		m_newWeapon = a_world.IsAliveEntity(a_newWeapon) ? a_newWeapon : Engine::ECS::Limits::INVALID_ENTITY;
		if (m_oldWeapon == Engine::ECS::Limits::INVALID_ENTITY && m_newWeapon == Engine::ECS::Limits::INVALID_ENTITY) return;

		// ずらす向き : ワールドの上を、取り付け口(武器の親)のローカルへ戻す(親の大きさも打ち消す)
		const Math::Vector3 _worldOffset = { 0.0f, OFFSET_METER, 0.0f };
		m_localOffset = _worldOffset;
		if (a_world.IsAliveEntity(a_mountEntity))
		{
			if (const auto* _pMountMat = a_world.RefData<Component::WorldMatrixComponent>(a_mountEntity))
			{
				m_localOffset = Math::Vector3::TransformNormal(_worldOffset, Math::Matrix(_pMountMat->worldMat).Invert());
			}
		}

		if (const auto* _pOld = (m_oldWeapon != Engine::ECS::Limits::INVALID_ENTITY) ? a_world.RefData<Component::LocalTransformComponent>(m_oldWeapon) : nullptr)
		{
			m_oldBasePos = _pOld->pos;
			m_oldBaseScale = _pOld->scale;
		}
		if (const auto* _pNew = (m_newWeapon != Engine::ECS::Limits::INVALID_ENTITY) ? a_world.RefData<Component::LocalTransformComponent>(m_newWeapon) : nullptr)
		{
			m_newBasePos = _pNew->pos;
			m_newBaseScale = _pNew->scale;
		}

		// 新しい武器は出たフレームから上に置く(元の位置に一瞬見えないように)
		Place(a_world, m_newWeapon, m_newBasePos, m_newBaseScale, 1.0f, IN_SCALE_FROM);

		m_time = 0.0f;
		m_isPlaying = true;
	}

	//======================================================================================
	// 進める
	//======================================================================================
	void WeaponSwapMotion::Tick(Engine::ECS::World& a_world, float a_dt)
	{
		if (!m_isPlaying) return;

		m_time += a_dt;

		// 古い武器 : 下へ抜けながら縮み、抜けきったら消す
		if (m_oldWeapon != Engine::ECS::Limits::INVALID_ENTITY)
		{
			if (!a_world.IsAliveEntity(m_oldWeapon))
			{
				m_oldWeapon = Engine::ECS::Limits::INVALID_ENTITY;
			}
			else if (m_time >= OUT_DURATION)
			{
				a_world.ReserveReleaseEntity(m_oldWeapon);
				m_oldWeapon = Engine::ECS::Limits::INVALID_ENTITY;
			}
			else
			{
				const float _e = EaseInQuad(m_time / OUT_DURATION);
				Place(a_world, m_oldWeapon, m_oldBasePos, m_oldBaseScale, -_e, std::max(1.0f - _e, OUT_SCALE_TO));
			}
		}

		// 新しい武器 : 上から降りて、行き過ぎて戻る
		if (m_newWeapon != Engine::ECS::Limits::INVALID_ENTITY && !a_world.IsAliveEntity(m_newWeapon))
		{
			m_newWeapon = Engine::ECS::Limits::INVALID_ENTITY;
		}
		if (m_newWeapon != Engine::ECS::Limits::INVALID_ENTITY)
		{
			const float _progress = std::clamp((m_time - IN_DELAY) / IN_DURATION, 0.0f, 1.0f);
			const float _e = EaseOutBack(_progress);
			Place(a_world, m_newWeapon, m_newBasePos, m_newBaseScale, 1.0f - _e, IN_SCALE_FROM + (1.0f - IN_SCALE_FROM) * _e);
		}

		// どちらも終わったら止める(最後は元の形へきっちり戻す)
		if (m_time >= IN_DELAY + IN_DURATION && m_oldWeapon == Engine::ECS::Limits::INVALID_ENTITY)
		{
			Finish(a_world);
		}
	}

	//======================================================================================
	// 終わった形にする
	//======================================================================================
	void WeaponSwapMotion::Finish(Engine::ECS::World& a_world)
	{
		if (!m_isPlaying) return;

		if (m_oldWeapon != Engine::ECS::Limits::INVALID_ENTITY && a_world.IsAliveEntity(m_oldWeapon))
		{
			a_world.ReserveReleaseEntity(m_oldWeapon);
		}
		Place(a_world, m_newWeapon, m_newBasePos, m_newBaseScale, 0.0f, 1.0f);

		m_oldWeapon = Engine::ECS::Limits::INVALID_ENTITY;
		m_newWeapon = Engine::ECS::Limits::INVALID_ENTITY;
		m_isPlaying = false;
	}

	//======================================================================================
	// 1本を置く
	//======================================================================================
	void WeaponSwapMotion::Place(Engine::ECS::World& a_world, Engine::ECS::Entity a_entity, const Math::Vector3& a_basePos, const Math::Vector3& a_baseScale, float a_offsetRate, float a_scaleRate) const
	{
		if (a_entity == Engine::ECS::Limits::INVALID_ENTITY || !a_world.IsAliveEntity(a_entity)) return;

		auto* _pTrans = a_world.RefData<Component::LocalTransformComponent>(a_entity);
		if (!_pTrans) return;

		_pTrans->pos = a_basePos + m_localOffset * a_offsetRate;
		_pTrans->scale = a_baseScale * std::max(a_scaleRate, 0.0f);
		_pTrans->isDirty = true;
	}
}
