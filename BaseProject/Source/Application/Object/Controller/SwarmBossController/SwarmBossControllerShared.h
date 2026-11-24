#pragma once

#include "Engine/Resource/Data/EffectAsset/EffectAsset.h"

//==========================================================================================
// SwarmBossController の .cpp どうしで使い回す小さな関数
// (SwarmBossController.cpp / Death / Body / Spawn / Editor に分けてある)
//==========================================================================================
namespace App::Object::SwarmBossShared
{
	//----------------------------------------------------------------------
	// 出し切ったら終わるエフェクトか(パーツが全部、長さを持っているか)。
	// 長さ0のパーツは出しっぱなしで終わらない
	//----------------------------------------------------------------------
	inline bool IsOneShotEffect(const Engine::Resource::EffectAsset& a_effect)
	{
		for (const auto& _part : a_effect.GetParticleParts())
		{
			if (_part.IsValid() && _part.timing.duration <= 0.0f) return false;
		}
		for (const auto& _part : a_effect.GetMeshParts())
		{
			if (_part.IsValid() && _part.timing.duration <= 0.0f) return false;
		}
		return true;
	}

	//----------------------------------------------------------------------
	// 半径 a_radius の球内に一様に散らした点(中心からの相対)
	// 同じ座標に重ねるとボイドの反発の向きが出ないのでばらまく
	//----------------------------------------------------------------------
	inline Math::Vector3 RandomInSphere(float a_radius)
	{
		Math::Vector3 _dir(
			Math::Random::Float(-1.0f, 1.0f),
			Math::Random::Float(-1.0f, 1.0f),
			Math::Random::Float(-1.0f, 1.0f));
		if (_dir.LengthSquared() < 1e-6f) _dir = Math::Vector3(0.0f, 0.0f, 1.0f);
		_dir.Normalize();

		// 半径は立方根で偏りを消す(そのままだと中心に寄る)
		const float _r = a_radius * std::cbrt(Math::Random::Float(0.0f, 1.0f));
		return _dir * _r;
	}

	// フェーズの表示名
	inline const char* GetPhaseDisplayName(size_t a_index)
	{
		switch (a_index)
		{
		case 0:  return "第1フェーズ(ワーム)";
		case 1:  return "第2フェーズ(円陣)";
		default: return "(不明)";
		}
	}
}
