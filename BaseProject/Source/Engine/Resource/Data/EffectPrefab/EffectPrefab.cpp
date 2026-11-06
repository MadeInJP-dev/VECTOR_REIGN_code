#include "EffectPrefab.h"

#include "../../../ECS/World/World.h"

namespace Engine::Resource
{
	//======================================================================================
	// シリアライズ
	//--------------------------------------------------------------------------------------
	// 寿命を先頭に置き、残りは Prefab と同じ並び(同じ階層)で書く。
	// 手で書き足すときも、プレハブのファイルに LifeTime を1行足した形で読める
	//======================================================================================
	void EffectPrefab::Archive(Persistence::Archive& a_ar, ECS::World* a_pWorld)
	{
		a_ar.Field("LifeTime", m_lifeTime);
		if (a_ar.GetMode() == Persistence::Archive::EMode::Load)
		{
			m_lifeTime = (std::max)(m_lifeTime, MIN_LIFE_TIME);
		}

		m_prefab.Archive(a_ar, a_pWorld);
	}
}
