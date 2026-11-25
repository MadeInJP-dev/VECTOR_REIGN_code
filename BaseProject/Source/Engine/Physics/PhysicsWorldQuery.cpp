#include "PhysicsWorld.h"

#include <Jolt/Jolt.h>
#include <Jolt/Physics/PhysicsSystem.h>
#include <Jolt/Physics/Body/BodyCreationSettings.h>
#include <Jolt/Physics/Body/BodyLock.h>
#include <Jolt/Physics/Collision/Shape/MeshShape.h>
#include <Jolt/Physics/Collision/Shape/HeightFieldShape.h>
#include <Jolt/Physics/Collision/Shape/ScaledShape.h>
#include <Jolt/Physics/Collision/Shape/ScaleHelpers.h>
#include <Jolt/Physics/Collision/RayCast.h>
#include <Jolt/Physics/Collision/CastResult.h>
#include <Jolt/Physics/Collision/CollisionCollectorImpl.h>
#include <Jolt/Physics/Collision/CollideShape.h>
#include <Jolt/Physics/Collision/ShapeCast.h>
#include <Jolt/Physics/Collision/Shape/CapsuleShape.h>
#include <Jolt/Physics/Collision/Shape/SphereShape.h>
#include <Jolt/Physics/Collision/Shape/BoxShape.h>
#include <Jolt/Physics/Collision/Shape/RotatedTranslatedShape.h>
#include <Jolt/Physics/Body/BodyFilter.h>
#include <Jolt/Physics/Collision/BroadPhase/BroadPhaseQuery.h>
#include <Jolt/Physics/Collision/TransformedShape.h>
#include <Jolt/Core/TempAllocator.h>
#include <Jolt/Core/JobSystem.h>

#include "PhysicsEngine.h"
#include "Internal/JoltMath.h"
#include "Internal/JoltShapeUtil.h"
#include "Core/PhysicsLayer.h"
#include "Core/PhysicsBroadPhaseLayer/PhysicsBroadPhaseLayer.h"
#include "Core/PhysicsObjectVsBroadPhaseLayerFilter/PhysicsObjectVsBroadPhaseLayerFilter.h"
#include "Core/PhysicsObjectLayerPairFilter/PhysicsObjectLayerPairFilter.h"

#include "Engine/Resource/Manager/ResourceManager/ResourceManager.h"
#include "Engine/Resource/Data/Model/Model.h"
#include "Engine/Resource/Data/Model/Mesh/Mesh.h"
#include "Engine/Graphics/DebugDraw/DebugDraw.h"

//==========================================================================================
// PhysicsWorld の問い合わせ : レイ・球の掃引・重なり・押し出し(空間は読むだけ)
//==========================================================================================
namespace Engine::Physics
{
	using Internal::IsMeshShape;

	namespace
	{
		//----------------------------------------------------------------------------------
		// 持ち主が a_ignore のボディを外す(自分自身に当たらないように)。
		// ボディの UserData に持ち主のエンティティを入れてある
		//
		// a_onlyMesh : 判定メッシュのボディだけを相手にする。
		//              押し出しは地形と敵のメッシュだけを相手にし、
		//              箱で概算している弾・ボイドからは押し出さないために使う
		//----------------------------------------------------------------------------------
		class IgnoreOwnerBodyFilter final : public JPH::BodyFilter
		{
		public:
			explicit IgnoreOwnerBodyFilter(ECS::Entity a_ignore, bool a_onlyMesh = false,
				ECS::Entity a_ignore2 = ECS::Limits::INVALID_ENTITY) noexcept
				: m_ignore(a_ignore), m_ignore2(a_ignore2), m_onlyMesh(a_onlyMesh) {}

			bool ShouldCollideLocked(const JPH::Body& a_body) const override
			{
				const JPH::uint64 _owner = a_body.GetUserData();
				if (_owner == static_cast<JPH::uint64>(m_ignore)) return false;
				if (_owner == static_cast<JPH::uint64>(m_ignore2)) return false;
				if (m_onlyMesh && !IsMeshShape(a_body.GetShape())) return false;
				return true;
			}

		private:
			ECS::Entity m_ignore = ECS::Limits::INVALID_ENTITY;
			ECS::Entity m_ignore2 = ECS::Limits::INVALID_ENTITY;
			bool m_onlyMesh = false;
		};

		bool IsFinite(const Math::Vector3& a_value)
		{
			return std::isfinite(a_value.x) && std::isfinite(a_value.y) && std::isfinite(a_value.z);
		}
	}

	bool PhysicsWorld::CastRay(const Math::Ray& a_ray, uint32_t a_queryMask, ECS::Entity a_ignore, RayHit& a_outHit) const
	{
		if (!m_upPhysicsSystem) return false;
		// 当たりに行く相手が1つも無い(ボイドの球のように「当てられる側」だけのもの)。
		// ブロードフェーズを辿るだけ無駄なので、Jolt へ行く前に抜ける
		if (a_queryMask == 0) return false;

		// NaN や長さ0の方向で Jolt の中まで行かせない(カメラ行列などから NaN が流れ込むことがある)
		if (!IsFinite(a_ray.origin) || !IsFinite(a_ray.direction)) return false;
		if (!(a_ray.maxDistance > 0.0f)) return false;

		const float _lenSq = a_ray.direction.LengthSquared();
		if (_lenSq < 1e-12f) return false;
		const Math::Vector3 _dir = a_ray.direction / std::sqrt(_lenSq);

		// Jolt のレイは「始点 + 方向×長さ」で、当たりは長さに対する割合で返る
		const JPH::RRayCast _ray(Internal::ToJoltR(a_ray.origin), Internal::ToJolt(_dir * a_ray.maxDistance));

		JPH::RayCastSettings _settings;
		_settings.mBackFaceModeTriangles = JPH::EBackFaceMode::CollideWithBackFaces;

		JPH::ClosestHitCollisionCollector<JPH::CastRayCollector> _collector;
		const LayerMaskQueryFilter _layerFilter(a_queryMask);
		const IgnoreOwnerBodyFilter _bodyFilter(a_ignore);

		m_upPhysicsSystem->GetNarrowPhaseQueryNoLock().CastRay(
			_ray, _settings, _collector, {}, _layerFilter, _bodyFilter);

		if (!_collector.HadHit()) return false;

		const JPH::RayCastResult& _hit = _collector.mHit;
		const JPH::RVec3 _position = _ray.GetPointOnRay(_hit.mFraction);

		// 法線と持ち主はボディから引く
		JPH::BodyLockRead _lock(m_upPhysicsSystem->GetBodyLockInterfaceNoLock(), _hit.mBodyID);
		if (!_lock.Succeeded()) return false;
		const JPH::Body& _body = _lock.GetBody();

		a_outHit.entity = static_cast<ECS::Entity>(_body.GetUserData());
		a_outHit.position = Internal::ToMath(JPH::Vec3(_position));
		a_outHit.normal = Internal::ToMath(_body.GetWorldSpaceSurfaceNormal(_hit.mSubShapeID2, _position));
		a_outHit.distance = _hit.mFraction * a_ray.maxDistance;
		return true;
	}

	bool PhysicsWorld::ResolveCapsule(Math::Vector3& a_pointA, Math::Vector3& a_pointB, float a_radius,
		uint32_t a_queryMask, ECS::Entity a_ignore, Math::Vector3& a_outCorrection, int a_iterations) const
	{
		a_outCorrection = {};
		if (!m_upPhysicsSystem) return false;
		// 当たりに行く相手が1つも無い(ボイドの球のように「当てられる側」だけのもの)。
		// ブロードフェーズを辿るだけ無駄なので、Jolt へ行く前に抜ける
		if (a_queryMask == 0) return false;
		if (!(a_radius > 0.0f) || !IsFinite(a_pointA) || !IsFinite(a_pointB)) return false;

		// めり込みの許容と、離しきるための余白
		constexpr float MIN_DEPTH = 1e-4f;	// これ以下のめり込みは無視
		constexpr float BIAS = 1e-3f;		// 完全に離すための微小バイアス

		// 三角形は表裏どちらにも当たる(判定メッシュの巻きの向きに頼らない)
		JPH::CollideShapeSettings _settings;
		_settings.mBackFaceMode = JPH::EBackFaceMode::CollideWithBackFaces;

		const JPH::NarrowPhaseQuery& _query = m_upPhysicsSystem->GetNarrowPhaseQueryNoLock();
		const LayerMaskQueryFilter _layerFilter(a_queryMask);
		// 押し出す相手は判定メッシュのボディだけ(箱で概算している弾・ボイドは無視)
		const IgnoreOwnerBodyFilter _bodyFilter(a_ignore, true);

		Math::Vector3 _total = {};
		bool _anyPush = false;

		// 反復して複数面(床+壁など)を解決する。1回ごとにいちばん深い接触を1つだけ解く
		for (int _it = 0; _it < a_iterations; ++_it)
		{
			const Math::Vector3 _axis = a_pointB - a_pointA;
			const float _length = _axis.Length();
			const Math::Vector3 _center = (a_pointA + a_pointB) * 0.5f;

			// 形状はその場で組む(ヒープに置かないので SetEmbedded)。
			// 長さが無ければ球、あればカプセル(Jolt のカプセルは Y 軸向きなので線分の向きへ回す)
			JPH::SphereShape _sphere(a_radius);
			_sphere.SetEmbedded();
			std::optional<JPH::CapsuleShape> _capsule;

			const JPH::Shape* _pShape = &_sphere;
			JPH::Quat _rotation = JPH::Quat::sIdentity();
			constexpr float MIN_LENGTH = 1e-5f;
			if (_length > MIN_LENGTH)
			{
				_capsule.emplace(_length * 0.5f, a_radius);
				_capsule->SetEmbedded();
				_pShape = &*_capsule;
				_rotation = JPH::Quat::sFromTo(JPH::Vec3::sAxisY(), Internal::ToJolt(_axis / _length));
			}

			const JPH::RMat44 _transform = JPH::RMat44::sRotationTranslation(_rotation, Internal::ToJoltR(_center));

			// いちばん深い接触だけ拾う(ClosestHit は めり込みが深いほど「近い」扱い)
			JPH::ClosestHitCollisionCollector<JPH::CollideShapeCollector> _collector;
			_query.CollideShape(_pShape, JPH::Vec3::sOne(), _transform, _settings, JPH::RVec3::sZero(),
				_collector, {}, _layerFilter, _bodyFilter);

			if (!_collector.HadHit()) break;

			const JPH::CollideShapeResult& _hit = _collector.mHit;
			if (_hit.mPenetrationDepth < MIN_DEPTH) break;

			// mPenetrationAxis は「相手(形状2)を押し出す向き」。こちらはその逆へ動く
			const JPH::Vec3 _penetrationAxis = _hit.mPenetrationAxis;
			if (_penetrationAxis.LengthSq() < 1e-12f) break;
			const Math::Vector3 _normal = Internal::ToMath(-_penetrationAxis.Normalized());

			const Math::Vector3 _push = _normal * (_hit.mPenetrationDepth + BIAS);
			a_pointA += _push;
			a_pointB += _push;
			_total += _push;
			_anyPush = true;
		}

		a_outCorrection = _total;
		return _anyPush;
	}

	bool PhysicsWorld::ResolveSphere(Math::Vector3& a_center, float a_radius,
		uint32_t a_queryMask, ECS::Entity a_ignore, Math::Vector3& a_outCorrection, int a_iterations) const
	{
		// 球は長さ0のカプセルとして押し出しを流用する
		Math::Vector3 _a = a_center;
		Math::Vector3 _b = a_center;
		const bool _pushed = ResolveCapsule(_a, _b, a_radius, a_queryMask, a_ignore, a_outCorrection, a_iterations);
		a_center += a_outCorrection;
		return _pushed;
	}

	bool PhysicsWorld::SweepSphere(const Math::Vector3& a_from, const Math::Vector3& a_to, float a_radius,
		uint32_t a_queryMask, ECS::Entity a_ignore, ECS::Entity a_ignore2, ShapeHit& a_outHit) const
	{
		if (!m_upPhysicsSystem) return false;
		// 当たりに行く相手が1つも無い(ボイドの球のように「当てられる側」だけのもの)。
		// ブロードフェーズを辿るだけ無駄なので、Jolt へ行く前に抜ける
		if (a_queryMask == 0) return false;
		if (!(a_radius > 0.0f) || !IsFinite(a_from) || !IsFinite(a_to)) return false;

		JPH::SphereShape _sphere(a_radius);
		_sphere.SetEmbedded();

		const JPH::RShapeCast _cast(
			&_sphere, JPH::Vec3::sOne(),
			JPH::RMat44::sTranslation(Internal::ToJoltR(a_from)),
			Internal::ToJolt(a_to - a_from));

		// 三角形も凸形状も表裏どちらにも当たる(判定メッシュの巻きの向きに頼らない)。
		// 始点で重なっていたときは、いちばん深い点を返させる
		JPH::ShapeCastSettings _settings;
		_settings.SetBackFaceMode(JPH::EBackFaceMode::CollideWithBackFaces);
		_settings.mReturnDeepestPoint = true;

		// 進む向きでいちばん手前(始点で重なっていれば、そのうち最も深いもの)
		JPH::ClosestHitCollisionCollector<JPH::CastShapeCollector> _collector;
		const LayerMaskQueryFilter _layerFilter(a_queryMask);
		const IgnoreOwnerBodyFilter _bodyFilter(a_ignore, false, a_ignore2);

		m_upPhysicsSystem->GetNarrowPhaseQueryNoLock().CastShape(
			_cast, _settings, JPH::RVec3::sZero(), _collector, {}, _layerFilter, _bodyFilter);

		if (!_collector.HadHit()) return false;

		const JPH::ShapeCastResult& _hit = _collector.mHit;
		JPH::BodyLockRead _lock(m_upPhysicsSystem->GetBodyLockInterfaceNoLock(), _hit.mBodyID2);
		if (!_lock.Succeeded()) return false;

		// mPenetrationAxis は「相手を押し出す向き」なので、相手の表面の法線(こちらを向く)はその逆
		const JPH::Vec3 _axis = _hit.mPenetrationAxis;
		a_outHit.entity = static_cast<ECS::Entity>(_lock.GetBody().GetUserData());
		a_outHit.position = Internal::ToMath(JPH::Vec3(_hit.mContactPointOn2));
		a_outHit.normal = (_axis.LengthSq() > 1e-12f) ? Internal::ToMath(-_axis.Normalized()) : Math::Vector3{};
		a_outHit.fraction = _hit.mFraction;
		return true;
	}

	bool PhysicsWorld::OverlapSphere(const Math::Vector3& a_center, float a_radius,
		uint32_t a_queryMask, ECS::Entity a_ignore, ECS::Entity a_ignore2, ShapeHit& a_outHit) const
	{
		if (!m_upPhysicsSystem) return false;
		// 当たりに行く相手が1つも無い(ボイドの球のように「当てられる側」だけのもの)。
		// ブロードフェーズを辿るだけ無駄なので、Jolt へ行く前に抜ける
		if (a_queryMask == 0) return false;
		if (!(a_radius > 0.0f) || !IsFinite(a_center)) return false;

		JPH::SphereShape _sphere(a_radius);
		_sphere.SetEmbedded();

		JPH::CollideShapeSettings _settings;
		_settings.mBackFaceMode = JPH::EBackFaceMode::CollideWithBackFaces;

		// いちばん深く重なっているもの
		JPH::ClosestHitCollisionCollector<JPH::CollideShapeCollector> _collector;
		const LayerMaskQueryFilter _layerFilter(a_queryMask);
		const IgnoreOwnerBodyFilter _bodyFilter(a_ignore, false, a_ignore2);

		m_upPhysicsSystem->GetNarrowPhaseQueryNoLock().CollideShape(
			&_sphere, JPH::Vec3::sOne(), JPH::RMat44::sTranslation(Internal::ToJoltR(a_center)),
			_settings, JPH::RVec3::sZero(), _collector, {}, _layerFilter, _bodyFilter);

		if (!_collector.HadHit()) return false;

		const JPH::CollideShapeResult& _hit = _collector.mHit;
		JPH::BodyLockRead _lock(m_upPhysicsSystem->GetBodyLockInterfaceNoLock(), _hit.mBodyID2);
		if (!_lock.Succeeded()) return false;

		const JPH::Vec3 _axis = _hit.mPenetrationAxis;
		a_outHit.entity = static_cast<ECS::Entity>(_lock.GetBody().GetUserData());
		a_outHit.position = Internal::ToMath(JPH::Vec3(_hit.mContactPointOn2));
		a_outHit.normal = (_axis.LengthSq() > 1e-12f) ? Internal::ToMath(-_axis.Normalized()) : Math::Vector3{};
		a_outHit.fraction = 0.0f;
		return true;
	}

	bool PhysicsWorld::OverlapSphereAll(const Math::Vector3& a_center, float a_radius,
		uint32_t a_queryMask, ECS::Entity a_ignore, ECS::Entity a_ignore2, std::vector<ShapeHit>& a_outHits) const
	{
		if (!m_upPhysicsSystem) return false;
		if (a_queryMask == 0) return false;
		if (!(a_radius > 0.0f) || !IsFinite(a_center)) return false;

		JPH::SphereShape _sphere(a_radius);
		_sphere.SetEmbedded();

		JPH::CollideShapeSettings _settings;
		_settings.mBackFaceMode = JPH::EBackFaceMode::CollideWithBackFaces;

		const LayerMaskQueryFilter _layerFilter(a_queryMask);
		const IgnoreOwnerBodyFilter _bodyFilter(a_ignore, false, a_ignore2);

		//------------------------------------------------------------------------------
		// 球に AABB がかかるボディを先に集め、ボディごとに「最初に当たった1つ」で打ち切る。
		//
		// 球を一度に全部へ当てる(AllHit)と、判定メッシュの三角形ごとに当たりが返る。
		// 機体(LightTacticalMech、約4万枚)のそばで爆発すると半径 3m で 2.6 万件になり、
		// 集めるだけで 20ms 近くかかっていた。知りたいのは誰が入っているかだけなので、
		// 三角形は1枚見つかれば十分
		//------------------------------------------------------------------------------
		JPH::AllHitCollisionCollector<JPH::CollideShapeBodyCollector> _bodyCollector;
		m_upPhysicsSystem->GetBroadPhaseQuery().CollideSphere(
			Internal::ToJolt(a_center), a_radius, _bodyCollector, {}, _layerFilter);
		if (!_bodyCollector.HadHit()) return false;

		// 持ち主ごとにいちばん深いものだけを残す。足し始めた位置より前は呼び出し側のもの
		const size_t _begin = a_outHits.size();
		std::vector<float> _depthVec;

		const JPH::RMat44 _sphereTransform = JPH::RMat44::sTranslation(Internal::ToJoltR(a_center));
		const JPH::BodyLockInterfaceNoLock& _lockInterface = m_upPhysicsSystem->GetBodyLockInterfaceNoLock();
		for (const JPH::BodyID& _bodyID : _bodyCollector.mHits)
		{
			JPH::BodyLockRead _lock(_lockInterface, _bodyID);
			if (!_lock.Succeeded()) continue;

			const JPH::Body& _body = _lock.GetBody();
			if (!_bodyFilter.ShouldCollideLocked(_body)) continue;

			JPH::AnyHitCollisionCollector<JPH::CollideShapeCollector> _collector;
			_body.GetTransformedShape().CollideShape(
				&_sphere, JPH::Vec3::sOne(), _sphereTransform, _settings, JPH::RVec3::sZero(), _collector);
			if (!_collector.HadHit()) continue;

			const JPH::CollideShapeResult& _hit = _collector.mHit;
			const ECS::Entity _owner = static_cast<ECS::Entity>(_body.GetUserData());

			const JPH::Vec3 _axis = _hit.mPenetrationAxis;
			ShapeHit _shapeHit = {};
			_shapeHit.entity = _owner;
			_shapeHit.position = Internal::ToMath(JPH::Vec3(_hit.mContactPointOn2));
			_shapeHit.normal = (_axis.LengthSq() > 1e-12f) ? Internal::ToMath(-_axis.Normalized()) : Math::Vector3{};
			_shapeHit.fraction = 0.0f;

			size_t _found = a_outHits.size();
			for (size_t _h = _begin; _h < a_outHits.size(); ++_h)
			{
				if (a_outHits[_h].entity == _owner) { _found = _h; break; }
			}

			if (_found == a_outHits.size())
			{
				a_outHits.push_back(_shapeHit);
				_depthVec.push_back(_hit.mPenetrationDepth);
			}
			else if (_hit.mPenetrationDepth > _depthVec[_found - _begin])
			{
				a_outHits[_found] = _shapeHit;
				_depthVec[_found - _begin] = _hit.mPenetrationDepth;
			}
		}

		return a_outHits.size() > _begin;
	}
}
