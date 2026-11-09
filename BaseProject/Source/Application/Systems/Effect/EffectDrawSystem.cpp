#include "EffectDrawSystem.h"

#include "Engine/ECS/World/World.h"
#include "Engine/Graphics/GraphicsEngine.h"
#include "Engine/Graphics/Particle/ParticleBufferManager.h"
#include "Engine/Graphics/LightManager/LightManager.h"
#include "Engine/Effect/EffectPlayer.h"
#include "Engine/Effect/Trail/TrailNodePool.h"
#include "Engine/Graphics/Particle/GPU/EmitterSlotPool/EmitterSlotPool.h"

#include "Application/Components/Effect/EffectRuntimeComponent.h"
#include "Application/Components/Effect/EffectOverrideComponent.h"
#include "Application/Components/Transform/WorldMatrixComponent.h"
#include "Application/Components/Movement/DesiredVelocityComponent.h"

namespace App::System
{
	namespace
	{
		// 動いた距離で出すパーツ : 1フレームにこれより動いたら瞬間移動として埋めない(m)
		constexpr float MAX_EMIT_MOVE_PER_FRAME = 30.0f;

		// 動いた距離で出すパーツ : 1フレームに出す数の上限
		constexpr int MAX_EMIT_PER_MOVE = 128;

		// 出す側からの上書きを行列にまとめたもの(置き場)
		struct EffectPlacement
		{
			float effectScale = 1.0f;		// 太さ・大きさの倍率
			float lengthScale = 1.0f;		// 束の長さの倍率
			Math::Matrix placeRot = {};		// 置き場の回転
			Math::Matrix effectWorld = {};	// メッシュとライトの置き場(持ち主の拡縮込み)
			Math::Matrix placeMat = {};		// パーティクルの置き場(持ち主の座標系の中)
			Math::Matrix ownerRT = {};		// 持ち主から拡縮を落とした行列
		};

		/// <summary>
		/// Local のパーツがあれば発生源の席を取り、席の行列を毎フレーム書く
		/// </summary>
		void UpdateEmitterSlot(
			Engine::Resource::ResourceManager* a_pResourceManager,
			Engine::Graphics::Particle::EmitterSlotPool* a_pSlotPool,
			const Engine::Resource::EffectAsset* a_pEffect,
			Component::EffectRuntimeComponent& a_runtime,
			const Math::Matrix& a_ownerWorld)
		{
			//----------------------------------------------------------
			// 発生源の席(ローカル空間のパーティクル用)
			//
			// エフェクト1つにつき1席。Local のパーツが1つでもあれば取る。
			// 行列は再生中かどうか・今フレーム出すかどうかに関係なく毎フレーム書く。
			// 出したフレームだけ書くと、
			//   ・発生レートが fps より低いと、出さないフレームに行列が古いまま描かれてガタつく
			//   ・止めた後の残り粒が、最後に出した位置に置き去りになる
			// 返すのはエンティティが消えるとき(EffectRuntimeComponent の Release)
			//----------------------------------------------------------
			bool _hasLocalPart = false;
			for (const auto& _part : a_pEffect->GetParticleParts())
			{
				if (!_part.IsValid()) continue;

				// パーツの上書き(Local / World)が先、無ければパーティクルアセットの設定
				if (_part.IsLocalSimulation(a_pResourceManager->Get(_part.particleHandle)))
				{
					_hasLocalPart = true;
					break;
				}
			}

			if (_hasLocalPart && !a_pSlotPool->IsValid(a_runtime.emitterSlot))
			{
				a_runtime.emitterSlot = a_pSlotPool->Acquire();
			}

			a_pSlotPool->SetTransform(a_runtime.emitterSlot, a_ownerWorld);
		}

		/// <summary>
		/// 止まりきったエフェクトが借りたままのライトとトレイルを返す
		/// </summary>
		void ReleaseStoppedResources(Engine::Graphics::GraphicsEngine* a_pGE, Component::EffectRuntimeComponent& a_runtime)
		{
			if (a_pGE && a_pGE->RefLightManager())
			{
				a_runtime.instance.ReleaseLights(*a_pGE->RefLightManager());
			}

			// トレイルも手放す。残りの点は寿命で消えるまで描かれる
			if (a_pGE && a_pGE->RefTrailNodePool())
			{
				a_runtime.instance.ReleaseTrails(*a_pGE->RefTrailNodePool());
			}
		}

		/// <summary>
		/// 出す側からの上書きを、行列1つにまとめる
		/// </summary>
		EffectPlacement BuildPlacement(const Component::EffectOverrideComponent& a_override, const Math::Matrix& a_ownerWorld)
		{
			//----------------------------------------------------------
			// 出す側からの上書きを、行列1つにまとめておく(置き場)
			//
			// アセットは共有なので、取り付け位置・向き・大きさの個体差は
			// コンポーネント側(EffectOverrideComponent)から受け取る。
			//   v * Scale * PlaceRot * Translate * ownerWorld
			// の順で掛けると「オーナーのローカル空間で、指定位置に指定の向きで置き、そこを中心に拡縮」になる。
			// パーツの位置と向きは、この置き場から見た相対になる。
			// パーティクルの発生位置もメッシュパーツもこの1つで済む
			//----------------------------------------------------------
			const float _effectScale = (a_override.effectScale > 0.0f) ? a_override.effectScale : 1.0f;

			// 束の長さの倍率。粒の初速へ掛けるので、寿命が同じなら
			// 飛ぶ距離＝噴射の長さがそのまま倍率ぶん伸びる。
			// 太さ(_effectScale)とは別物なので、掛ける先も分けてある
			const float _lengthScale = (a_override.effectLengthScale > 0.0f) ? a_override.effectLengthScale : 1.0f;

			//----------------------------------------------------------
			// 置き場の回転 : 上書きの向き(持ち主の座標系)を +Z にした回転
			//
			// 以前は上書きの向きでパーツの向きを丸ごと差し替えていたので、
			// 向きの違うパーツを並べたエフェクトに上書きを掛けると、全部が同じ向きになっていた。
			// 今は置き場ごと回すので、パーツ同士の向きの関係は崩れない
			// (パーツの向きが +Z なら、上書きの向きにそのまま一致する)。
			// 上書きが無ければ回さない
			//----------------------------------------------------------
			Math::Matrix _placeRot = {};
			if (a_override.isOverrideTransform)
			{
				_placeRot = Engine::Graphics::Particle::MakeEmitMatrix(
					Math::Vector3(0.0f, 0.0f, 0.0f),
					Math::Vector3(a_override.overrideEmitDir),
					Math::Vector3(0.0f, 1.0f, 0.0f));
			}

			Math::Matrix _effectWorld = a_ownerWorld;
			if (a_override.isOverrideTransform || _effectScale != 1.0f)
			{
				_effectWorld =
					Math::Matrix::CreateScale(_effectScale) *
					_placeRot *
					Math::Matrix::CreateTranslation(a_override.overridePosOffset) *
					a_ownerWorld;
			}

			//----------------------------------------------------------
			// パーティクル用 : 置き場(持ち主の座標系の中) と、持ち主から拡縮を落とした行列
			//
			// パーティクルの発生位置・向きには持ち主の拡縮を掛けない。
			// 粒の大きさ・速さ・散らばりにも掛けておらず、ローカルで回す粒の席も拡縮を落としてあるので、
			// それに揃えて「出す瞬間」は Local / World のどちらでも同じ位置・向きになるようにしてある。
			// (メッシュとライトのパーツは物なので、上の _effectWorld で持ち主の拡縮ごと置く)
			//----------------------------------------------------------
			const Math::Matrix _placeMat =
				Math::Matrix::CreateScale(_effectScale) *
				_placeRot *
				Math::Matrix::CreateTranslation(a_override.overridePosOffset);
			const Math::Matrix _ownerRT = Engine::Graphics::Particle::EmitterSlotPool::StripScale(a_ownerWorld);

			return { _effectScale, _lengthScale, _placeRot, _effectWorld, _placeMat, _ownerRT };
		}

		/// <summary>
		/// 粒の発生位置と噴き出す向きを、パーツの指定(space)から決める
		/// </summary>
		void ResolveEmitSource(
			const Engine::ECS::SystemContext& a_ctx,
			Engine::ECS::Entity a_self,
			const Engine::Resource::EffectParticlePart& a_part,
			const Math::Matrix& a_placeToSim,
			const Math::Matrix& a_placeRotToSim,
			const Math::Matrix& a_ownerRT,
			UINT a_emitterIndex,
			Math::Vector3& a_outPos,
			Math::Vector3& a_outDir)
		{
			switch (a_part.space)
			{
			case Engine::Resource::EEffectSpace::WorldMatrix:
				// 置き場の原点と前方向(+Z)
				a_outPos = a_placeToSim.Translation();
				a_outDir = Math::Vector3::TransformNormal(Math::Vector3(0.0f, 0.0f, 1.0f), a_placeRotToSim);
				break;

			case Engine::Resource::EEffectSpace::ReverseVelocity:
			{
				// 進行方向の逆へ吹く(噴射・排気)。
				// 弾やミサイルは見た目の姿勢が進行方向と一致しないので、
				// 行列の軸ではなく実際の速度から向きを取る(置き場の回転も使わない)。
				// DesiredVelocityComponent はこのクエリに含めない
				// (持たないエンティティのエフェクトまで止まってしまうため)
				a_outPos = Math::Vector3::Transform(Math::Vector3(a_part.posOffset), a_placeToSim);

				// 速度はワールドの向き
				Math::Vector3 _worldDir;

				// RefData は持っていないコンポーネントなら nullptr を返す
				if (a_ctx.pWorld->HasComponent<Component::DesiredVelocityComponent>(a_self))
				{
					if (const auto* _pVel = a_ctx.pWorld->RefData<Component::DesiredVelocityComponent>(a_self))
					{
						_worldDir = -Math::Vector3(_pVel->value);
					}
				}

				// 止まっている(または速度を持たない)ときは後ろ向き＝持ち主の +Z の逆
				if (_worldDir.LengthSquared() <= 1e-8f)
				{
					_worldDir = -Math::Vector3(a_ownerRT._31, a_ownerRT._32, a_ownerRT._33);
				}

				// ローカルで回す粒なら、席の座標系へ戻す。
				// 席は拡縮を落とした行列なので、回転の逆は転置で済む
				a_outDir = (a_emitterIndex != 0)
					? Math::Vector3::TransformNormal(_worldDir, a_ownerRT.Transpose())
					: _worldDir;
				break;
			}

			case Engine::Resource::EEffectSpace::LocalOffset:
			default:
				// 置き場を基準に、パーツのオフセット位置・向きを合成
				a_outPos = Math::Vector3::Transform(Math::Vector3(a_part.posOffset), a_placeToSim);
				a_outDir = Math::Vector3::TransformNormal(Math::Vector3(a_part.emitDir), a_placeRotToSim);
				break;
			}
		}

		/// <summary>
		/// 動いた距離に合わせて発生数と発生位置を直す。このフレームは出さないなら false
		/// </summary>
		bool ApplyMoveEmit(
			Component::EffectRuntimeComponent& a_runtime,
			const Engine::Resource::EffectParticlePart& a_part,
			size_t a_partIndex,
			const Math::Matrix& a_ownerRT,
			UINT a_emitterIndex,
	int& a_ioEmitCount,
	float& a_outMoveLength,
			Math::Vector3& a_ioPos,
			Math::Vector3& a_ioDir)
		{
			auto& _instance = a_runtime.instance;

			// 動きはワールドで測る。ローカルで回す粒の発生位置は席の中なので動かない
			const Math::Vector3 _worldPos = (a_emitterIndex != 0) ? Math::Vector3::Transform(a_ioPos, a_ownerRT) : a_ioPos;
			const Math::Vector3 _move = _worldPos - _instance.lastEmitPos[a_partIndex];
			float _moveDist = _instance.hasLastEmitPos[a_partIndex] ? _move.Length() : 0.0f;
			_instance.lastEmitPos[a_partIndex] = _worldPos;
			_instance.hasLastEmitPos[a_partIndex] = true;

			// 瞬間移動(出現位置への移動など)の間は埋めない
			if (_moveDist > MAX_EMIT_MOVE_PER_FRAME) _moveDist = 0.0f;

			if (a_part.maxEmitSpeed > 0.0f && _moveDist > a_part.maxEmitSpeed * _instance.lastDeltaTime)
			{
				a_ioEmitCount = 0;
			}

			if (a_part.emitPerMeter > 0.0f && _instance.wasEmitting[a_partIndex] && a_emitterIndex == 0)
			{
				_instance.meterAccum[a_partIndex] += _moveDist * a_part.emitPerMeter;
				const int _moveCount = (std::min)(static_cast<int>(_instance.meterAccum[a_partIndex]), MAX_EMIT_PER_MOVE);
				_instance.meterAccum[a_partIndex] -= static_cast<float>(static_cast<int>(_instance.meterAccum[a_partIndex]));

				if (_moveCount > 0)
				{
					a_ioEmitCount += _moveCount;
					a_outMoveLength = _moveDist;
					a_ioDir = _move;
					a_ioPos -= _move * 0.5f;
				}
			}

			if (a_ioEmitCount <= 0) return false;
			return true;
		}

		/// <summary>
		/// GPU へ渡す発生データを組む
		/// </summary>
		Engine::Graphics::Particle::EmitterData BuildEmitData(
			const Engine::Resource::EffectAsset* a_pEffect,
			const Engine::Resource::EffectParticlePart& a_part,
			size_t a_partIndex,
			const float* a_pParams,
			const Engine::Resource::ParticlesAsset* a_pParticle,
			const EffectPlacement& a_place,
			const Math::Vector3& a_pos,
			const Math::Vector3& a_dir,
			const Math::Vector3& a_up,
			int a_emitCount,
			UINT a_emitterIndex,
			float a_moveLength)
		{
			Engine::Graphics::Particle::EmitterData _emitData = {};

			// 発生行列と、その回転(粒の板の向きに使う)を一緒に入れる。
			// 形状はシェーダーがローカル(+Z が噴き出す向き)で作って、この行列を掛ける。
			// 方向の正規化と 0 ベクトルの安全策もここが持つ
			Engine::Graphics::Particle::SetEmitTransform(_emitData, a_pos, a_dir, a_up);
			_emitData.emitCount     = static_cast<UINT>(a_emitCount);

			// 大きさとばらつき半径も一緒に拡縮する。
			// 粒だけ大きくして散らばりが元のままだと、束が太らずに粒が重なるだけになる
			_emitData.baseScale      = a_part.baseScale * a_place.effectScale *
				a_pEffect->EvaluateParamScale(Engine::Resource::EEffectParamTarget::ParticleSize, a_partIndex, a_pParams);
			_emitData.positionRadius = a_part.positionRadius * a_place.effectScale;
			_emitData.positionExtents = a_part.positionExtents * a_place.effectScale;
			_emitData.positionExtents.z += a_moveLength * 0.5f;
			_emitData.directionAngle = DirectX::XMConvertToRadians(a_part.directionAngle);
			_emitData.emitShape      = static_cast<UINT>(a_part.emitShape);
			_emitData.emitterIndex   = a_emitterIndex;
			_emitData.minScale       = a_part.minScale;
			_emitData.maxScale       = a_part.maxScale;

			// 初速だけ長さの倍率で伸ばす。寿命は触らないので、
			// 束は同じ濃さのまま前へ伸びる(寿命側を伸ばすと尾を引いて残る)
			// 個体ごとのパラメータの倍率(ParticleSpeed)も初速に掛ける
			const float _speedScale = a_place.lengthScale *
				a_pEffect->EvaluateParamScale(Engine::Resource::EEffectParamTarget::ParticleSpeed, a_partIndex, a_pParams);
			_emitData.minSpeed    = a_pParticle->GetInitalSpeedMin() * _speedScale;
			_emitData.maxSpeed    = a_pParticle->GetInitalSpeedMax() * _speedScale;
			_emitData.minLifeTime = a_pParticle->GetLifeTimeMin();
			_emitData.maxLifeTime = a_pParticle->GetLifeTimeMax();

			// 板の回転(アセットは度で持っている)
			_emitData.minRotation        = DirectX::XMConvertToRadians(a_pParticle->GetRotationMin());
			_emitData.maxRotation        = DirectX::XMConvertToRadians(a_pParticle->GetRotationMax());
			_emitData.minAngularVelocity = DirectX::XMConvertToRadians(a_pParticle->GetAngularVelocityMin());
			_emitData.maxAngularVelocity = DirectX::XMConvertToRadians(a_pParticle->GetAngularVelocityMax());

			return _emitData;
		}

		/// <summary>
		/// パーティクルのパーツごとに、このフレームのぶんを GPU へ要求する
		/// </summary>
		void EmitParticleParts(
			const Engine::ECS::SystemContext& a_ctx,
			Engine::ECS::Entity a_self,
			Engine::Resource::ResourceManager* a_pResourceManager,
			Engine::Graphics::Particle::ParticleBufferManager* a_pParticleManager,
			const Engine::Resource::EffectAsset* a_pEffect,
			Component::EffectRuntimeComponent& a_runtime,
			const Component::EffectOverrideComponent& a_override,
			const EffectPlacement& a_place)
		{
			const auto& _particleParts = a_pEffect->GetParticleParts();
			const size_t _partCount =
				std::min<size_t>(_particleParts.size(), Engine::Resource::EFFECT_PARTICLE_MAX);

			for (size_t _p = 0; _p < _partCount; ++_p)
			{
				const auto& _part = _particleParts[_p];

				// このフレームの発生数に、個体ごとのパラメータの倍率を掛ける(結び付けが無ければ 1)
				const float* _pParams = a_override.params;
				const float _countScale = a_pEffect->EvaluateParamScale(
					Engine::Resource::EEffectParamTarget::ParticleEmitCount, _p, _pParams);
				int _emitCount = static_cast<int>(
					std::lround(static_cast<float>(a_runtime.instance.pendingEmit[_p]) * (std::max)(_countScale, 0.0f)));
				const bool _isMoveEmit = _part.emitPerMeter > 0.0f || _part.maxEmitSpeed > 0.0f;
				if (_emitCount <= 0 && !_isMoveEmit) continue;

				// パーティクルアセットが引けなければ出しようがない
				auto* _pParticle = a_pResourceManager->Get(_part.particleHandle);
				if (!_pParticle) continue;

				//--------------------------------------------------
				// 発生源(位置・噴き出す向き・上の手がかり)を決める
				//
				// パーツの位置と向きは置き場から見た値。それを「粒を保存する空間」へ移す。
				//   Local : 席(持ち主から拡縮を落とした行列)の座標系。ワールドへ戻すのは描画時(ParticleVS)
				//   World : ワールド。席と同じ「拡縮を落とした持ち主」を掛ける
				// 掛ける行列が違うだけで式は同じなので、出す瞬間の位置と向きは一致する。
				// 違うのは、出したあとに発生源へ追従するかどうかだけ。
				//
				// 上の手がかりは、噴き出す向きを軸にした回転(ロール)を決める。
				// 板を発生源に合わせる向き(EmitterAxis / EmitterFacing)で効く
				//--------------------------------------------------
				const bool _isLocal = _part.IsLocalSimulation(_pParticle);

				// 席が取れていなければ 0(単位行列)になり、ワールド空間として出る
				UINT _emitterIndex = 0;
				if (_isLocal)
				{
					_emitterIndex = Engine::Graphics::Particle::EmitterSlotPool::ToGPUIndex(a_runtime.emitterSlot);
				}

				// 持ち主の座標系 → 粒を保存する空間(Local は席の座標系のままなので単位行列)
				Math::Matrix _ownerToSim = Math::Matrix::Identity();
				if (_emitterIndex == 0)
				{
					_ownerToSim = a_place.ownerRT;
				}

				const Math::Matrix _placeToSim    = a_place.placeMat * _ownerToSim;	// 位置用(エフェクトの拡縮込み)
				const Math::Matrix _placeRotToSim = a_place.placeRot * _ownerToSim;	// 向き用(長さは MakeEmitMatrix が揃える)

				Math::Vector3 _pos;
				Math::Vector3 _dir;
				const Math::Vector3 _up = Math::Vector3::TransformNormal(Math::Vector3(0.0f, 1.0f, 0.0f), _placeRotToSim);

				ResolveEmitSource(a_ctx, a_self, _part, _placeToSim, _placeRotToSim, a_place.ownerRT, _emitterIndex, _pos, _dir);

				//--------------------------------------------------
				// 動きに合わせて出す
				//
				// 前のフレームからの移動を見て、速すぎるなら通常の発生を止め、
				// 距離ぶんの粒を動いた区間へ均等に散らす(+Z を区間の向きにして箱で散らす)。
				// 連続発生は1フレームぶんが同じ位置に出るので、高速だと点々と離れてしまう
				//--------------------------------------------------
				float _moveLength = 0.0f;
				if (_isMoveEmit && !ApplyMoveEmit(a_runtime, _part, _p, a_place.ownerRT, _emitterIndex, _emitCount, _moveLength, _pos, _dir)) continue;

				//--------------------------------------------------
				// エミットデータ構築
				// 散らばり方はエフェクト側、速度と寿命と板の回転はパーティクルアセット側
				//--------------------------------------------------
				const Engine::Graphics::Particle::EmitterData _emitData = BuildEmitData(
					a_pEffect, _part, _p, _pParams, _pParticle, a_place, _pos, _dir, _up, _emitCount, _emitterIndex, _moveLength);

				a_pParticleManager->ReserveEmit(_part.particleHandle, _emitData);
			}
		}

		/// <summary>
		/// メッシュのパーツを描画命令へ積む
		/// </summary>
		void SubmitMeshParts(
			const Engine::ECS::SystemContext& a_ctx,
			Engine::Resource::ResourceManager* a_pResourceManager,
			Engine::Graphics::GraphicsEngine* a_pGE,
			const Engine::Resource::EffectAsset* a_pEffect,
			const Component::EffectRuntimeComponent& a_runtime,
			const Component::EffectOverrideComponent& a_override,
			const EffectPlacement& a_place)
		{
			const auto& _meshParts = a_pEffect->GetMeshParts();

			for (size_t _m = 0; _m < _meshParts.size(); ++_m)
			{
				auto* _pModel = a_pResourceManager->Get(_meshParts[_m].modelHandle);
				if (!_pModel) continue;

				// 今出している時間帯かどうかも含めて、アセット側が組んでくれる
				Math::Matrix  _meshWorld;
				Math::Color   _colorScale;
				Math::Vector3 _emissiveAdd;
				if (!Engine::Effect::EffectPlayer::BuildMeshDraw(
					*a_pEffect, _m, a_runtime.instance, a_place.effectWorld,
					_meshWorld, _colorScale, _emissiveAdd))
				{
					continue;
				}

				// 個体ごとのパラメータの倍率(結び付けが無ければ 1)。
				// 大きさはメッシュ自身の原点を中心に掛ける
				const float _meshScale = a_pEffect->EvaluateParamScale(
					Engine::Resource::EEffectParamTarget::MeshScale, _m, a_override.params);
				if (_meshScale != 1.0f)
				{
					_meshWorld = Math::Matrix::CreateScale(_meshScale) * _meshWorld;
				}
				_emissiveAdd *= a_pEffect->EvaluateParamScale(
					Engine::Resource::EEffectParamTarget::MeshEmissive, _m, a_override.params);

				// エミッシブテクスチャの倍率(emissiveScale)は素通し
				Engine::Graphics::ModelSubmitDesc _desc = {};
				_desc.pWorld = a_ctx.pWorld;
				_desc.modelHandle = _meshParts[_m].modelHandle;
				_desc.worldMat = _meshWorld;
				_desc.colorScale = _colorScale;
				_desc.bloomAdd = _emissiveAdd;
				a_pGE->RefDrawSubmitter()->SubmitModel(_desc);
			}
		}

		/// <summary>
		/// 出している間だけポイントライトを借りて、毎フレーム値を書く
		/// </summary>
		void UpdateLightParts(
			Engine::Graphics::LightManager* a_pLightManager,
			const Engine::Resource::EffectAsset* a_pEffect,
			Component::EffectRuntimeComponent& a_runtime,
			const EffectPlacement& a_place)
		{
			for (size_t _l = 0; _l < Engine::Resource::EFFECT_POINTLIGHT_MAX; ++_l)
			{
				auto& _lightHandle = a_runtime.instance.lightHandles[_l];

				Engine::Graphics::PointLight _light = {};
				const bool _isShow = Engine::Effect::EffectPlayer::BuildLightDraw(
					*a_pEffect, _l, a_runtime.instance, a_place.effectWorld, a_place.effectScale, _light);

				if (!_isShow)
				{
					if (_lightHandle.IsValid())
					{
						a_pLightManager->RemoveLight(_lightHandle);
						_lightHandle = {};
					}
					continue;
				}

				if (!_lightHandle.IsValid())
				{
					_lightHandle = a_pLightManager->AllocatePL();
					if (!_lightHandle.IsValid()) continue;	// 上限まで点いている
				}

				if (auto* _pLight = a_pLightManager->RefLight(_lightHandle))
				{
					*_pLight = _light;
				}
			}
		}

		/// <summary>
		/// 引いている間だけ点の履歴を借りて、毎フレーム今の位置を渡す
		/// </summary>
		void UpdateTrailParts(
			Engine::Effect::TrailNodePool* a_pTrailPool,
			const Engine::Resource::EffectAsset* a_pEffect,
			Component::EffectRuntimeComponent& a_runtime,
			const EffectPlacement& a_place)
		{
			for (size_t _t = 0; _t < Engine::Resource::EFFECT_TRAIL_MAX; ++_t)
			{
				auto& _trailHandle = a_runtime.instance.trailHandles[_t];

				Math::Vector3 _trailPos;
				Engine::Effect::TrailStyle _style = {};
				const bool _isShow = Engine::Effect::EffectPlayer::BuildTrailPoint(
					*a_pEffect, _t, a_runtime.instance, a_place.effectWorld, a_place.effectScale, _trailPos, _style);

				if (!_isShow)
				{
					if (_trailHandle.IsValid()) a_pTrailPool->Detach(_trailHandle);
					continue;
				}

				if (!_trailHandle.IsValid())
				{
					_trailHandle = a_pTrailPool->Acquire();
				}

				if (auto* _pNode = a_pTrailPool->Ref(_trailHandle))
				{
					_pNode->SetStyle(_style);
					_pNode->AddPoint(_trailPos);
				}
			}
		}
	}

	//==========================================================================================
	// EffectDrawSystem
	//
	// EffectUpdateSystem が決めたぶんを、実際に出す。
	//
	//   パーティクル : パーツごとの pendingEmit 個を GPU へ emit 要求する
	//   メッシュ     : パーツごとの行列と色を組んで描画命令に積む
	//   トレイル     : パーツごとの今の位置を、借りている点の履歴(TrailNode)へ渡す。
	//                  帯を組んで描くのは GraphicsEngine と TransparentPass
	//
	// どちらも発生源はエフェクトが付いているエンティティのワールド行列。
	// パーツ側は「そこからどうずらすか」しか持たないので、
	// 同じエフェクトを別の場所・別の相手に付け回せる。
	//==========================================================================================
	void EffectDrawSystem::Init(Engine::ECS::World& a_world)
	{
		// 発生源の席を取って持つので、EffectRuntimeComponent は書き込み
		a_world.ActiveTask<Component::EffectRuntimeComponent, const Component::EffectOverrideComponent, const Component::WorldMatrixComponent>(
			Engine::ECS::ESystemPhase::Draw,
			"EffectDrawSystem",
			[]
			(
				Engine::ECS::Chunk* a_pChunk,
				uint32_t a_count,
				const Engine::ECS::SystemContext& a_ctx,
				std::span<Component::EffectRuntimeComponent> a_runtimeArray,
				std::span<const Component::EffectOverrideComponent> a_overrideArray,
				std::span<const Component::WorldMatrixComponent> a_worldMatArray
				)
			{
				auto* _pResourceManager = a_ctx.pServices->pResourceManager;
				auto* _pGE = a_ctx.pServices->pGraphicsEngine;
				if (!_pResourceManager || !_pGE) return;

				auto* _pParticleManager = _pGE->RefParticleManager();
				auto* _pSlotPool = _pParticleManager ? _pParticleManager->RefEmitterSlotPool() : nullptr;

				for (size_t _i = 0; _i < a_count; ++_i)
				{
					Component::EffectRuntimeComponent& _runtime = a_runtimeArray[_i];
					const Component::EffectOverrideComponent& _override = a_overrideArray[_i];

					auto* _pEffect = _pResourceManager->Ref(_runtime.effectHandle);
					if (!_pEffect) continue;

					const Math::Matrix _ownerWorld(a_worldMatArray[_i].worldMat);
					const Engine::ECS::Entity _self = a_pChunk->entityData[_i];

					if (_pSlotPool)
					{
						UpdateEmitterSlot(_pResourceManager, _pSlotPool, _pEffect, _runtime, _ownerWorld);
					}

					// 再生中か、止めている最中(OnStop の火花などを出している)なら出す。
					// 止まりきったものが借りたままのライトは、ここで返す(点きっぱなしにしない)
					if (!_runtime.instance.IsActive())
					{
						ReleaseStoppedResources(_pGE, _runtime);
						continue;
					}

					const EffectPlacement _place = BuildPlacement(_override, _ownerWorld);

					//----------------------------------------------------------
					// パーティクル
					//----------------------------------------------------------
					if (_pParticleManager)
					{
						EmitParticleParts(a_ctx, _self, _pResourceManager, _pParticleManager, _pEffect, _runtime, _override, _place);
					}

					//----------------------------------------------------------
					// メッシュ
					//----------------------------------------------------------
					if (_pGE)
					{
						SubmitMeshParts(a_ctx, _pResourceManager, _pGE, _pEffect, _runtime, _override, _place);
					}

					//----------------------------------------------------------
					// ライト
					//
					// 出している間だけポイントライトを借りて、毎フレーム値を書く。
					// 出す時間帯から外れたら返す(点きっぱなしにしない)。
					// 返し損ねたものはエンティティが消えるとき(EffectRuntimeComponent の Release)に返る
					//----------------------------------------------------------
					if (_pGE && _pGE->RefLightManager())
					{
						UpdateLightParts(_pGE->RefLightManager(), _pEffect, _runtime, _place);
					}

					//----------------------------------------------------------
					// トレイル
					//
					// 引いている間だけ点の履歴(TrailNode)を借りて、毎フレーム今の位置を渡す。
					// 引く時間帯から外れたら手放す : 点はプールに残って尾から消えていき、
					// 次に引き始めたときは新しい帯になる(前の帯と繋がらない)
					//----------------------------------------------------------
					if (_pGE && _pGE->RefTrailNodePool())
					{
						UpdateTrailParts(_pGE->RefTrailNodePool(), _pEffect, _runtime, _place);
					}
				}
			}
		);
	}
}
