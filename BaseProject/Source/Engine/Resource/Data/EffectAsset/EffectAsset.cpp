#include "EffectAsset.h"

#include "Engine/Resource/Manager/ResourceManager/ResourceManager.h"

namespace Engine::Resource
{
	const char* ToString(EEffectSpace a_space)
	{
		switch (a_space)
		{
		case EEffectSpace::LocalOffset:		return "LocalOffset";
		case EEffectSpace::WorldMatrix:		return "WorldMatrix";
		case EEffectSpace::ReverseVelocity:	return "ReverseVelocity";
		default:							return "Unknown";
		}
	}

	const char* ToString(EEffectParamTarget a_target)
	{
		switch (a_target)
		{
		case EEffectParamTarget::ParticleEmitCount:	return "ParticleEmitCount";
		case EEffectParamTarget::ParticleSpeed:		return "ParticleSpeed";
		case EEffectParamTarget::ParticleSize:		return "ParticleSize";
		case EEffectParamTarget::MeshScale:			return "MeshScale";
		case EEffectParamTarget::MeshEmissive:		return "MeshEmissive";
		case EEffectParamTarget::SoundVolume:		return "SoundVolume";
		default:									return "Unknown";
		}
	}

	//======================================================================================
	// EffectLightPart
	//======================================================================================
	void EffectLightPart::Archive(Persistence::Archive& a_ar)
	{
		a_ar.Field("PosOffset", posOffset);
		a_ar.Field("Color", color);
		a_ar.Field("Brightness", brightness);
		a_ar.Field("Range", range);

		timing.Archive(a_ar);

		a_ar.Field("EndBrightness", endBrightness);
		a_ar.Field("Trigger", timing.trigger);
	}

	const char* ToString(EEffectTrailBlend a_blend)
	{
		switch (a_blend)
		{
		case EEffectTrailBlend::AlphaBlend:	return "AlphaBlend";
		case EEffectTrailBlend::Additive:	return "Additive";
		default:							return "Unknown";
		}
	}

	//======================================================================================
	// EffectTrailPart
	//======================================================================================
	void EffectTrailPart::Archive(Persistence::Archive& a_ar)
	{
		a_ar.Field("PosOffset", posOffset);

		timing.Archive(a_ar);
		a_ar.Field("Trigger", timing.trigger);

		a_ar.Field("LifeTime", lifeTime);
		a_ar.Field("MaxPoints", maxPoints);
		a_ar.Field("MinVertexDistance", minVertexDistance);

		a_ar.Field("Width", width);
		a_ar.Field("EndWidth", endWidth);
		a_ar.Field("HeadColor", headColor);
		a_ar.Field("TailColor", tailColor);
		a_ar.Field("Intensity", intensity);
		a_ar.Field("Blend", blend);
		a_ar.Field("TextureGUID", textureGUID);

		// ※ 追加は末尾に。バイナリは順次読みなので途中に挿すと既存データが全部ずれる
	}

	//======================================================================================
	// EffectParamBinding
	//======================================================================================
	void EffectParamBinding::Archive(Persistence::Archive& a_ar)
	{
		a_ar.Field("ParamIndex", paramIndex);
		a_ar.Field("Target", target);
		a_ar.Field("PartIndex", partIndex);
		a_ar.Field("ScaleAtZero", scaleAtZero);
		a_ar.Field("ScaleAtOne", scaleAtOne);
	}

	const char* ToString(EEffectSimulationSpace a_space)
	{
		switch (a_space)
		{
		case EEffectSimulationSpace::Inherit:	return "Inherit";
		case EEffectSimulationSpace::World:		return "World";
		case EEffectSimulationSpace::Local:		return "Local";
		default:								return "Unknown";
		}
	}

	const char* ToString(EEffectTrigger a_trigger)
	{
		switch (a_trigger)
		{
		case EEffectTrigger::OnPlay:	return "OnPlay";
		case EEffectTrigger::OnStop:	return "OnStop";
		default:						return "Unknown";
		}
	}

	//======================================================================================
	// EffectTiming
	//======================================================================================
	void EffectTiming::Archive(Persistence::Archive& a_ar)
	{
		a_ar.Field("StartDelay", startDelay);
		a_ar.Field("Duration", duration);
	}

	//======================================================================================
	// EffectParticlePart
	//======================================================================================
	void EffectParticlePart::Archive(Persistence::Archive& a_ar)
	{
		a_ar.Field("ParticleGUID", particleGUID);

		a_ar.Field("Space", space);
		a_ar.Field("PosOffset", posOffset);
		a_ar.Field("EmitDir", emitDir);

		a_ar.Field("EmitCount", emitCount);
		a_ar.Field("EmitRate", emitRate);

		timing.Archive(a_ar);

		a_ar.Field("BaseScale", baseScale);
		a_ar.Field("MinScale", minScale);
		a_ar.Field("MaxScale", maxScale);
		a_ar.Field("PositionRadius", positionRadius);
		a_ar.Field("DirectionAngle", directionAngle);

		// ※ 追加は末尾に。バイナリは順次読みなので途中に挿すと既存データが全部ずれる
		a_ar.Field("EmitShape", emitShape);
		a_ar.Field("Trigger", timing.trigger);
		a_ar.Field("SimulationSpace", simulationSpace);
		a_ar.Field("PositionExtents", positionExtents);
	}

	bool EffectParticlePart::IsLocalSimulation(const ParticlesAsset* a_pParticle) const
	{
		switch (simulationSpace)
		{
		case EEffectSimulationSpace::World:	return false;
		case EEffectSimulationSpace::Local:	return true;
		case EEffectSimulationSpace::Inherit:
		default:
			return a_pParticle && a_pParticle->IsLocalSpace();
		}
	}

	//======================================================================================
	// EffectMeshPart
	//======================================================================================
	void EffectMeshPart::Archive(Persistence::Archive& a_ar)
	{
		a_ar.Field("ModelGUID", modelGUID);

		a_ar.Field("PosOffset", posOffset);
		a_ar.Field("Rotation", rotation);
		a_ar.Field("Scale", scale);

		timing.Archive(a_ar);

		a_ar.Field("ColorScale", colorScale);
		a_ar.Field("EmissiveColor", emissiveColor);
		a_ar.Field("EmissiveIntensity", emissiveIntensity);

		a_ar.Field("EndScale", endScale);
		a_ar.Field("EndAlpha", endAlpha);
		a_ar.Field("EndEmissiveIntensity", endEmissiveIntensity);

		// ※ 追加は末尾に
		a_ar.Field("Trigger", timing.trigger);
	}

	//======================================================================================
	// EffectSoundPart
	//======================================================================================
	void EffectSoundPart::Archive(Persistence::Archive& a_ar)
	{
		a_ar.Field("SoundGUID", soundGUID);

		timing.Archive(a_ar);

		a_ar.Field("Vol", vol);
		a_ar.Field("IsLoop", isLoop);
		a_ar.Field("Is3DSound", is3DSound);
		a_ar.Field("DistanceScaler", distanceScaler);
		a_ar.Field("IsWaitFinish", isWaitFinish);

		// ※ 追加は末尾に
		a_ar.Field("Trigger", timing.trigger);
		a_ar.Field("MinInterval", minInterval);
		a_ar.Field("MaxConcurrent", maxConcurrent);
	}

	//======================================================================================
	// EffectAsset : 編集
	//======================================================================================
	bool EffectAsset::AddParticlePart()
	{
		if (m_particleParts.size() >= EFFECT_PARTICLE_MAX) return false;
		m_particleParts.emplace_back();
		return true;
	}

	bool EffectAsset::AddMeshPart()
	{
		if (m_meshParts.size() >= EFFECT_MESH_MAX) return false;
		m_meshParts.emplace_back();
		return true;
	}

	bool EffectAsset::AddSoundPart()
	{
		if (m_soundParts.size() >= EFFECT_SOUND_MAX) return false;
		m_soundParts.emplace_back();
		return true;
	}

	void EffectAsset::RemoveParticlePart(size_t a_index)
	{
		if (a_index >= m_particleParts.size()) return;
		m_particleParts.erase(m_particleParts.begin() + a_index);
	}

	void EffectAsset::RemoveMeshPart(size_t a_index)
	{
		if (a_index >= m_meshParts.size()) return;
		m_meshParts.erase(m_meshParts.begin() + a_index);
	}

	void EffectAsset::RemoveSoundPart(size_t a_index)
	{
		if (a_index >= m_soundParts.size()) return;
		m_soundParts.erase(m_soundParts.begin() + a_index);
	}

	bool EffectAsset::AddLightPart()
	{
		if (m_lightParts.size() >= EFFECT_POINTLIGHT_MAX) return false;
		m_lightParts.emplace_back();
		return true;
	}

	void EffectAsset::RemoveLightPart(size_t a_index)
	{
		if (a_index >= m_lightParts.size()) return;
		m_lightParts.erase(m_lightParts.begin() + a_index);
	}

	bool EffectAsset::AddTrailPart()
	{
		if (m_trailParts.size() >= EFFECT_TRAIL_MAX) return false;
		m_trailParts.emplace_back();
		return true;
	}

	void EffectAsset::RemoveTrailPart(size_t a_index)
	{
		if (a_index >= m_trailParts.size()) return;
		m_trailParts.erase(m_trailParts.begin() + a_index);
	}

	bool EffectAsset::AddParamBinding()
	{
		if (m_paramBindings.size() >= EFFECT_PARAM_BINDING_MAX) return false;
		m_paramBindings.emplace_back();
		return true;
	}

	void EffectAsset::RemoveParamBinding(size_t a_index)
	{
		if (a_index >= m_paramBindings.size()) return;
		m_paramBindings.erase(m_paramBindings.begin() + a_index);
	}

	float EffectAsset::EvaluateParamScale(EEffectParamTarget a_target, size_t a_partIndex, const float* a_pParams) const
	{
		float _scale = 1.0f;
		for (const auto& _binding : m_paramBindings)
		{
			if (_binding.target != a_target) continue;
			if (_binding.partIndex >= 0 && static_cast<size_t>(_binding.partIndex) != a_partIndex) continue;
			if (_binding.paramIndex < 0 || static_cast<size_t>(_binding.paramIndex) >= EFFECT_PARAM_MAX) continue;

			const float _value = a_pParams ? a_pParams[_binding.paramIndex] : 0.0f;

			// 同じ先へ複数結び付けたら掛け合わせる
			_scale *= _binding.Evaluate(_value);
		}
		return _scale;
	}

	bool EffectAsset::HasParamBinding(EEffectParamTarget a_target) const
	{
		for (const auto& _binding : m_paramBindings)
		{
			if (_binding.target == a_target) return true;
		}
		return false;
	}

	//======================================================================================
	// EffectAsset : 保存・読み込み
	//======================================================================================
	namespace
	{
		//==================================================================================
		// パーツの並びを1つ読み書きする
		//
		// ファイルに入っている数はそのまま読み切ってから、上限で切り捨てる。
		// 途中で打ち切るとバイナリの読み位置がずれて、後ろに続く並びまで壊れる
		//==================================================================================
		template<typename TPart>
		void ArchivePartArray(Persistence::Archive& a_ar, const char* a_name, std::vector<TPart>& a_parts, size_t a_max)
		{
			size_t _count = a_parts.size();
			if (!a_ar.BeginArray(a_name, _count)) return;

			if (a_ar.IsLoading())
			{
				a_parts.assign(_count, TPart{});
			}

			for (size_t _i = 0; _i < _count; ++_i)
			{
				if (a_ar.BeginObject(_i))
				{
					a_parts[_i].Archive(a_ar);
					a_ar.EndObject();
				}
			}
			a_ar.EndArray();

			if (a_ar.IsLoading() && a_parts.size() > a_max)
			{
				a_parts.resize(a_max);
			}
		}
	}

	void EffectAsset::Archive(Persistence::Archive& a_ar)
	{
		a_ar.StringField("Name", m_name);

		// 並びは個数から書くので、パーツを増やしても既存のファイルは読める。
		// バイナリはキーを持たない順次読みなので、並びを足すときは必ず末尾へ
		// (中身の並びを変えた場合はバイナリが崩れるので作り直しが要る)。
		// 上限はどれも実体側(EffectInstance)の進行状態が固定長だから
		ArchivePartArray(a_ar, "ParticleParts", m_particleParts, EFFECT_PARTICLE_MAX);
		ArchivePartArray(a_ar, "MeshParts", m_meshParts, EFFECT_MESH_MAX);
		ArchivePartArray(a_ar, "SoundParts", m_soundParts, EFFECT_SOUND_MAX);
		ArchivePartArray(a_ar, "ParamBindings", m_paramBindings, EFFECT_PARAM_BINDING_MAX);
		ArchivePartArray(a_ar, "LightParts", m_lightParts, EFFECT_POINTLIGHT_MAX);
		ArchivePartArray(a_ar, "TrailParts", m_trailParts, EFFECT_TRAIL_MAX);

		//------------------------------------------------------------------
		// パーティクルパーツの、動きに合わせて出す設定
		//
		// パーツの中へ足すとバイナリの順次読みで次のパーツがずれるので、別の並びとして末尾に置く。
		// 無いファイルは既定値(使わない)のまま読まれる
		//------------------------------------------------------------------
		size_t _moveEmitCount = m_particleParts.size();
		if (a_ar.BeginArray("ParticleMoveEmit", _moveEmitCount))
		{
			for (size_t _i = 0; _i < _moveEmitCount; ++_i)
			{
				if (!a_ar.BeginObject(_i)) continue;

				EffectParticlePart _dummy = {};
				auto& _part = (_i < m_particleParts.size()) ? m_particleParts[_i] : _dummy;
				a_ar.Field("EmitPerMeter", _part.emitPerMeter);
				a_ar.Field("MaxEmitSpeed", _part.maxEmitSpeed);

				a_ar.EndObject();
			}
			a_ar.EndArray();
		}
	}

	bool EffectAsset::HasStopParts() const
	{
		for (const auto& _part : m_particleParts) { if (_part.IsValid() && _part.timing.IsStopTrigger()) return true; }
		for (const auto& _part : m_meshParts)     { if (_part.IsValid() && _part.timing.IsStopTrigger()) return true; }
		for (const auto& _part : m_soundParts)    { if (_part.IsValid() && _part.timing.IsStopTrigger()) return true; }
		for (const auto& _part : m_lightParts)    { if (_part.IsValid() && _part.timing.IsStopTrigger()) return true; }
		for (const auto& _part : m_trailParts)    { if (_part.IsValid() && _part.timing.IsStopTrigger()) return true; }
		return false;
	}

	void EffectAsset::ResolveReferences(ResourceManager& a_resourceManager)
	{
		auto& _resourceManager = a_resourceManager;

		for (auto& _part : m_particleParts)
		{
			if (!_part.IsValid())
			{
				_part.particleHandle = {};
				continue;
			}
			_part.particleHandle = _resourceManager.LoadImmediate<ParticlesAsset>(_part.particleGUID);
		}

		for (auto& _part : m_meshParts)
		{
			if (!_part.IsValid())
			{
				_part.modelHandle = {};
				continue;
			}
			_part.modelHandle = _resourceManager.LoadImmediate<Model>(_part.modelGUID);
		}

		// 波形はここで読んでおく。
		// 実際に鳴らすのは声(SoundInstance)の方で、そちらは使う側が1つずつ持つが、
		// 元の波形は全員で共有できる。持っておかないと
		// 初めて鳴らすエフェクトが湧いた瞬間に読み込みが走る
		for (auto& _part : m_soundParts)
		{
			if (!_part.IsValid())
			{
				_part.soundHandle = {};
				continue;
			}
			_part.soundHandle = _resourceManager.LoadImmediate<Sound>(_part.soundGUID);
		}

		// トレイルに貼る絵
		for (auto& _part : m_trailParts)
		{
			if (_part.textureGUID == Core::DEFAULT_GUID)
			{
				_part.textureHandle = {};
				continue;
			}
			_part.textureHandle = _resourceManager.LoadImmediate<Texture>(_part.textureGUID);
		}
	}

}
