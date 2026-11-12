#include "PoseModifierApply.h"

#include "Engine/Resource/Data/Model/Model.h"

namespace Engine::Graphics::Animation
{
	namespace
	{
		//==================================================================================
		// 共通
		//==================================================================================

		/// <summary>このフレームのローカルを根元まで掛けて、ノードのワールド(モデル空間)を求める</summary>
		/// <param name="a_nodes">モデルのノード</param>
		/// <param name="a_pose">ポーズ</param>
		/// <param name="a_nodeIndex">ノード番号</param>
		/// <returns>モデル空間の行列</returns>
		Math::Matrix CalcWorld(const std::vector<Resource::Node>& a_nodes, std::span<const Resource::NodePoseMatrix> a_pose, int a_nodeIndex)
		{
			Math::Matrix _world = Math::Matrix::Identity();
			for (int _idx = a_nodeIndex; _idx >= 0; _idx = a_nodes[_idx].parent)
			{
				_world = _world * a_pose[_idx].local;
			}
			return _world;
		}

		/// <summary>-π〜π に丸める</summary>
		/// <param name="a_rad">角度(ラジアン)</param>
		/// <returns>丸めた角度</returns>
		float WrapAngle(float a_rad)
		{
			constexpr float PI = DirectX::XM_PI;
			constexpr float TWO_PI = DirectX::XM_2PI;
			a_rad = std::fmod(a_rad + PI, TWO_PI);
			if (a_rad < 0.0f) a_rad += TWO_PI;
			return a_rad - PI;
		}

		//==================================================================================
		// 加算(旧 AdditivePoseSystem)
		//==================================================================================

		/// <summary>回転の前方ベクトルから Yaw / Pitch(ラジアン)を取り出す(行ベクトル規約なので第3行)</summary>
		/// <param name="a_quat">回転</param>
		/// <param name="a_outYaw">Yaw</param>
		/// <param name="a_outPitch">Pitch</param>
		void ExtractYawPitch(const Math::Quaternion& a_quat, float& a_outYaw, float& a_outPitch)
		{
			Math::Matrix _mat = Math::Matrix::CreateFromQuaternion(a_quat);
			Math::Vector3 _forward(_mat._31, _mat._32, _mat._33);
			_forward.Normalize();

			a_outYaw = std::atan2f(_forward.x, _forward.z);
			a_outPitch = -std::asinf(std::clamp(_forward.y, -1.0f, 1.0f));
		}

		/// <summary>
		/// モデル空間の回転を、ボーンのバインドポーズの向きでボーン空間へ移す(qBone = qBind * qModel * conj(qBind))
		/// </summary>
		/// <param name="a_modelQuat">モデル空間の回転</param>
		/// <param name="a_bindWorld">ボーンのバインドポーズのワールド</param>
		/// <returns>ボーン空間の回転。バインド行列が壊れていればモデル空間のまま</returns>
		Math::Quaternion ToBoneSpace(const Math::Quaternion& a_modelQuat, const Math::Matrix& a_bindWorld)
		{
			Math::Matrix _bindMat(a_bindWorld);
			Math::Vector3 _bindScale;
			Math::Quaternion _bindRot;
			Math::Vector3 _bindTrans;
			if (!_bindMat.Decompose(_bindScale, _bindRot, _bindTrans)) return a_modelQuat;

			Math::Quaternion _result = _bindRot * a_modelQuat * _bindRot.Conjugate();
			_result.Normalize();
			return _result;
		}

		/// <summary>照準と機体の向きの差を可動域で切り、追従させた今の狙いの回転を返す</summary>
		/// <param name="a_settings">設定</param>
		/// <param name="a_rState">状態(currentAim を進める)</param>
		/// <param name="a_input">入力</param>
		/// <param name="a_bodyConj">機体の向きの逆</param>
		/// <param name="a_dt">経過時間</param>
		/// <returns>今の狙いの回転(モデル空間)</returns>
		Math::Quaternion UpdateAim(const AdditivePoseSettings& a_settings, AdditivePoseState& a_rState, const AnimatorInput& a_input, const Math::Quaternion& a_bodyConj, float a_dt)
		{
			// 既定は視点角。ロック中は「自分 → ロック相手」の向きから作り直す
			// (視点角には自分の位置が入っていないので、自機が画面の中央から外れるほどずれる)
			float _aimYaw = DirectX::XMConvertToRadians(a_input.lookYawDeg);
			float _aimPitch = DirectX::XMConvertToRadians(-a_input.lookPitchDeg);
			if (a_input.isLocked)
			{
				Math::Vector3 _toTarget = a_input.lockedPosition - a_input.bodyPosition;
				const float _lenSq = _toTarget.LengthSquared();
				if (_lenSq > 1e-6f)
				{
					_toTarget /= std::sqrt(_lenSq);
					_aimYaw = std::atan2(_toTarget.x, _toTarget.z);
					_aimPitch = std::asin(std::clamp(-_toTarget.y, -1.0f, 1.0f));
				}
			}

			Math::Quaternion _lookQuat = Math::Quaternion::CreateFromYawPitchRoll(_aimYaw, _aimPitch, 0.0f);
			_lookQuat.Normalize();

			Math::Quaternion _offsetQuat = _lookQuat * a_bodyConj;
			_offsetQuat.Normalize();

			// 可動域で切ってから作り直す(ロールは捨てる)
			float _yaw = 0.0f;
			float _pitch = 0.0f;
			ExtractYawPitch(_offsetQuat, _yaw, _pitch);
			const float _yawLimit = DirectX::XMConvertToRadians(a_settings.yawLimitDeg);
			const float _pitchLimit = DirectX::XMConvertToRadians(a_settings.pitchLimitDeg);
			_yaw = std::clamp(_yaw, -_yawLimit, _yawLimit);
			_pitch = std::clamp(_pitch, -_pitchLimit, _pitchLimit);

			Math::Quaternion _targetAim = Math::Quaternion::CreateFromYawPitchRoll(_yaw, _pitch, 0.0f);
			_targetAim.Normalize();

			Math::Quaternion _currentAim = a_rState.currentAim;
			if (_currentAim.LengthSquared() < 1e-6f) _currentAim = Math::Quaternion::Identity();

			const float _t = std::min(a_settings.followRate * a_dt, 1.0f);
			_currentAim = Math::Quaternion::Slerp(_currentAim, _targetAim, _t);
			_currentAim.Normalize();
			a_rState.currentAim = _currentAim;
			return _currentAim;
		}

		/// <summary>進行方向の逆へ手足を流すバネを進め、モデル空間の速度を返す(速度で駆動する)</summary>
		/// <param name="a_settings">設定</param>
		/// <param name="a_rState">状態(遅れのバネを進める)</param>
		/// <param name="a_input">入力(実速度があればそれ、無ければ目標速度)</param>
		/// <param name="a_bodyConj">機体の向きの逆</param>
		/// <param name="a_dt">経過時間</param>
		/// <returns>モデル空間の速度(x:右 y:上 z:前)</returns>
		Math::Vector3 UpdateLagSpring(const AdditivePoseSettings& a_settings, AdditivePoseState& a_rState, const AnimatorInput& a_input, const Math::Quaternion& a_bodyConj, float a_dt)
		{
			const Math::Vector3 _velocity = a_input.hasActualVelocity ? a_input.actualVelocity : a_input.desiredVelocity;
			const Math::Vector3 _velModel = Math::Vector3::Transform(_velocity, a_bodyConj);

			const float _lagLimit = DirectX::XMConvertToRadians(a_settings.lagLimitDeg);
			Math::Vector3 _lagTarget = {};
			_lagTarget.x = std::clamp(_velModel.z * a_settings.lagScale, -_lagLimit, _lagLimit);
			_lagTarget.y = 0.0f;
			_lagTarget.z = std::clamp(-_velModel.x * a_settings.lagScale, -_lagLimit, _lagLimit);

			Math::Vector3 _lagAngle = a_rState.lagAngle;
			Math::Vector3 _lagVel = a_rState.lagVelocity;
			_lagVel += ((_lagTarget - _lagAngle) * a_settings.lagStiffness - _lagVel * a_settings.lagDamping) * a_dt;
			_lagAngle += _lagVel * a_dt;
			_lagAngle.x = std::clamp(_lagAngle.x, -_lagLimit, _lagLimit);
			_lagAngle.y = std::clamp(_lagAngle.y, -_lagLimit, _lagLimit);
			_lagAngle.z = std::clamp(_lagAngle.z, -_lagLimit, _lagLimit);

			a_rState.lagAngle = _lagAngle;
			a_rState.lagVelocity = _lagVel;
			return _velModel;
		}

		/// <summary>地上と空中の混ぜ具合を進める(空中用の系統を持つものだけ)</summary>
		/// <param name="a_settings">設定</param>
		/// <param name="a_rState">状態(airBlend を進める)</param>
		/// <param name="a_input">入力</param>
		/// <param name="a_dt">経過時間</param>
		void UpdateAirBlend(const AdditivePoseSettings& a_settings, AdditivePoseState& a_rState, const AnimatorInput& a_input, float a_dt)
		{
			const bool _hasAirChannel = std::any_of(a_settings.bones.begin(), a_settings.bones.end(),
				[](const AdditivePoseSettings::Bone& a_bone) { return a_bone.channel == EAdditiveChannel::AimArm || a_bone.channel == EAdditiveChannel::LagBody; });

			// チャージダッシュは地面すれすれでも体ごと倒したいので空中扱い
			bool _isAir = a_input.isChargeDashing;
			if (_hasAirChannel && a_input.hasGroundState) _isAir |= !a_input.isGround;

			if (_hasAirChannel)
			{
				const float _airTarget = _isAir ? 1.0f : 0.0f;
				const float _airStep = a_settings.airBlendRate * a_dt;
				if (a_rState.airBlend < _airTarget)	a_rState.airBlend = (std::min)(a_rState.airBlend + _airStep, _airTarget);
				else								a_rState.airBlend = (std::max)(a_rState.airBlend - _airStep, _airTarget);
			}
			else
			{
				a_rState.airBlend = 0.0f;
			}
		}

		/// <summary>体全体の前のめりの角度をバネで追わせる(動き方で最大角を変える)</summary>
		/// <param name="a_settings">設定</param>
		/// <param name="a_rState">状態(前のめりのバネを進める)</param>
		/// <param name="a_input">入力</param>
		/// <param name="a_velModel">モデル空間の速度</param>
		/// <param name="a_dt">経過時間</param>
		void UpdateBodyLean(const AdditivePoseSettings& a_settings, AdditivePoseState& a_rState, const AnimatorInput& a_input, const Math::Vector3& a_velModel, float a_dt)
		{
			const float _leanDeg =
				a_input.isChargeDashing ? a_settings.leanDashDeg :
				a_input.isBoost ? a_settings.leanBoostDeg :
				a_settings.leanNormalDeg;

			Math::Vector3 _leanTarget = {};
			const float _horizSpeed = std::sqrt(a_velModel.x * a_velModel.x + a_velModel.z * a_velModel.z);
			if (a_rState.airBlend > 0.0f && _horizSpeed > 1e-3f)
			{
				const float _speedRate = (a_settings.leanFullSpeed > 0.0f) ? std::clamp(_horizSpeed / a_settings.leanFullSpeed, 0.0f, 1.0f) : 1.0f;
				const float _leanRad = DirectX::XMConvertToRadians(_leanDeg) * _speedRate;
				_leanTarget.x = (a_velModel.z / _horizSpeed) * _leanRad;
				_leanTarget.z = (-a_velModel.x / _horizSpeed) * _leanRad;
			}

			Math::Vector3 _leanAngle = a_rState.bodyLeanAngle;
			Math::Vector3 _leanVel = a_rState.bodyLeanVelocity;
			_leanVel += ((_leanTarget - _leanAngle) * a_settings.leanStiffness - _leanVel * a_settings.leanDamping) * a_dt;
			_leanAngle += _leanVel * a_dt;
			a_rState.bodyLeanAngle = _leanAngle;
			a_rState.bodyLeanVelocity = _leanVel;
		}

		/// <summary>各ボーンへ加算の回転を掛ける</summary>
		/// <param name="a_settings">設定</param>
		/// <param name="a_state">状態</param>
		/// <param name="a_nodes">モデルのノード</param>
		/// <param name="a_weight">地上用の効き(全体の効き × ステートごとの効き)</param>
		/// <param name="a_rPose">ポーズ</param>
		void ApplyAdditiveBones(const AdditivePoseSettings& a_settings, const AdditivePoseState& a_state, const std::vector<Resource::Node>& a_nodes, float a_weight, std::span<Resource::NodePoseMatrix> a_rPose)
		{
			const float _airBlend = a_state.airBlend;
			const float _groundBlend = 1.0f - _airBlend;
			const Math::Vector3 _lagAngle = a_state.lagAngle;
			const Math::Vector3 _leanAngle = a_state.bodyLeanAngle;

			auto _MakeLagQuat = [&_lagAngle](const AdditivePoseSettings::Bone& a_bone, float a_scale)
				{
					return
						Math::Quaternion::CreateFromAxisAngle(Math::Vector3(1.0f, 0.0f, 0.0f), _lagAngle.x * a_bone.axisScale.x * a_scale) *
						Math::Quaternion::CreateFromAxisAngle(Math::Vector3(0.0f, 1.0f, 0.0f), _lagAngle.y * a_bone.axisScale.y * a_scale) *
						Math::Quaternion::CreateFromAxisAngle(Math::Vector3(0.0f, 0.0f, 1.0f), _lagAngle.z * a_bone.axisScale.z * a_scale);
				};

			// 空中用はステートごとの効きを掛けず、全体の効きだけを掛ける(腕はレティクルへ向けきる)
			const float _airWeight = std::clamp(a_settings.masterWeight, 0.0f, 1.0f) * _airBlend;

			// 前のめりは 90 度近くまで倒すので、1本の軸まわりの回転として作る(順に掛けると斜めでねじれる)
			auto _MakeLeanQuat = [&_leanAngle](const AdditivePoseSettings::Bone& a_bone, float a_scale)
				{
					Math::Vector3 _rot(
						_leanAngle.x * a_bone.axisScale.x * a_scale,
						_leanAngle.y * a_bone.axisScale.y * a_scale,
						_leanAngle.z * a_bone.axisScale.z * a_scale);
					const float _angle = _rot.Length();
					if (!(_angle > 1e-6f)) return Math::Quaternion::Identity();
					return Math::Quaternion::CreateFromAxisAngle(_rot / _angle, _angle);
				};

			// 前のめりの合計。腕は腰の子なので、AimArm ではこの分を打ち消してから狙いを足す
			Math::Quaternion _bodyLeanQuat = Math::Quaternion::Identity();
			if (_airWeight > 0.0f)
			{
				for (const auto& _bone : a_settings.bones)
				{
					if (_bone.channel != EAdditiveChannel::LagBody) continue;
					_bodyLeanQuat = _bodyLeanQuat * _MakeLeanQuat(_bone, _bone.share * _airWeight);
				}
				_bodyLeanQuat.Normalize();
			}

			for (const auto& _bone : a_settings.bones)
			{
				if (_bone.nodeIndex < 0) continue;
				if (static_cast<size_t>(_bone.nodeIndex) >= a_rPose.size()) continue;
				if (static_cast<size_t>(_bone.nodeIndex) >= a_nodes.size()) continue;

				Math::Quaternion _modelQuat = Math::Quaternion::Identity();
				switch (_bone.channel)
				{
				case EAdditiveChannel::Aim:
				{
					// 系統の中の配分だけ効かせる(空中では腕へ任せて止める)
					const float _share = std::clamp(_bone.share * a_weight * _groundBlend, 0.0f, 1.0f);
					_modelQuat = Math::Quaternion::Slerp(Math::Quaternion::Identity(), a_state.currentAim, _share);
					break;
				}
				case EAdditiveChannel::AimArm:
				{
					// 空中だけ、腕で狙う。前のめりで傾いた分を打ち消してから狙いを足す
					const float _share = std::clamp(_bone.share * _airWeight, 0.0f, 1.0f);
					if (_share <= 0.0f) continue;
					const Math::Quaternion _aimPart = Math::Quaternion::Slerp(Math::Quaternion::Identity(), a_state.currentAim, _share);
					const Math::Quaternion _cancelPart = Math::Quaternion::Slerp(Math::Quaternion::Identity(), _bodyLeanQuat.Conjugate(), std::clamp(_bone.share, 0.0f, 1.0f));
					_modelQuat = _aimPart * _cancelPart;
					break;
				}
				case EAdditiveChannel::LagBody:
				{
					// 空中だけ、腰を支点に体全体を前のめりにする
					const float _scale = _bone.share * _airWeight;
					if (_scale == 0.0f) continue;
					_modelQuat = _MakeLeanQuat(_bone, _scale);
					break;
				}
				default:
				{
					const float _channelScale = (_bone.channel == EAdditiveChannel::LagArm) ? a_settings.lagArmScale : a_settings.lagLegScale;
					_modelQuat = _MakeLagQuat(_bone, _bone.share * a_weight * _channelScale);
					break;
				}
				}
				_modelQuat.Normalize();

				// ボーン空間へ移して、今の local の前から掛ける
				const Math::Quaternion _boneQuat = ToBoneSpace(_modelQuat, a_nodes[_bone.nodeIndex].worldTransform);
				const Math::Matrix _local(a_rPose[_bone.nodeIndex].local);
				a_rPose[_bone.nodeIndex].local = Math::Matrix::CreateFromQuaternion(_boneQuat) * _local;
			}
		}

		/// <summary>加算を1つ掛ける(状態を進めてからポーズへ)</summary>
		/// <param name="a_settings">設定</param>
		/// <param name="a_rState">状態</param>
		/// <param name="a_ctx">入力など</param>
		/// <param name="a_rPose">ポーズ</param>
		void ApplyAdditivePose(const AdditivePoseSettings& a_settings, AdditivePoseState& a_rState, const PoseModifierContext& a_ctx, std::span<Resource::NodePoseMatrix> a_rPose)
		{
			if (a_settings.bones.empty()) return;
			const AnimatorInput& _input = *a_ctx.pInput;

			Math::Quaternion _bodyQuat = _input.bodyRotation;
			if (_bodyQuat.LengthSquared() < 1e-6f) _bodyQuat = Math::Quaternion::Identity();
			_bodyQuat.Normalize();
			const Math::Quaternion _bodyConj = _bodyQuat.Conjugate();

			UpdateAim(a_settings, a_rState, _input, _bodyConj, a_ctx.dt);
			const Math::Vector3 _velModel = UpdateLagSpring(a_settings, a_rState, _input, _bodyConj, a_ctx.dt);
			UpdateAirBlend(a_settings, a_rState, _input, a_ctx.dt);
			UpdateBodyLean(a_settings, a_rState, _input, _velModel, a_ctx.dt);

			// 効きが 0 でも状態は進めてある(戻したときに飛ばないように)
			const float _weight = std::clamp(a_settings.masterWeight * a_ctx.stateAdditiveWeight, 0.0f, 1.0f);
			if (_weight <= 0.0f) return;

			ApplyAdditiveBones(a_settings, a_rState, a_ctx.pModel->GetOriginalNodeVec(), _weight, a_rPose);
		}

		//==================================================================================
		// 腰のひねり(旧 LowerBodyTurnSystem)
		//==================================================================================

		/// <summary>水平方向のベクトルから Yaw を作る(左手系で +Z が前)</summary>
		/// <param name="a_dir">向き</param>
		/// <param name="a_minLength">これより短ければ作らない</param>
		/// <param name="a_outYaw">Yaw</param>
		/// <returns>作れたら true</returns>
		bool CalcYawFromDir(const Math::Vector3& a_dir, float a_minLength, float& a_outYaw)
		{
			const float _lenSq = a_dir.x * a_dir.x + a_dir.z * a_dir.z;
			if (!(_lenSq > a_minLength * a_minLength) || !(_lenSq > 1e-8f)) return false;
			a_outYaw = std::atan2(a_dir.x, a_dir.z);
			return true;
		}

		/// <summary>機体と脚の向きの差の分だけ腰をひねり、上半身の根元で打ち消す</summary>
		/// <param name="a_settings">設定</param>
		/// <param name="a_rState">状態(脚の向きを進める)</param>
		/// <param name="a_ctx">入力など</param>
		/// <param name="a_rPose">ポーズ</param>
		void ApplyLowerBodyTurn(const LowerBodyTurnSettings& a_settings, LowerBodyTurnState& a_rState, const PoseModifierContext& a_ctx, std::span<Resource::NodePoseMatrix> a_rPose)
		{
			const AnimatorInput& _input = *a_ctx.pInput;

			const Math::Vector3 _bodyForward = Math::Matrix::CreateFromQuaternion(_input.bodyRotation).Forward();
			float _bodyYaw = 0.0f;
			if (!CalcYawFromDir(_bodyForward, 0.0f, _bodyYaw)) return;

			if (!a_rState.isLegYawValid)
			{
				a_rState.legYaw = _bodyYaw;
				a_rState.isLegYawValid = true;
			}

			// 接地していない間とチャージダッシュ中は機体の正面(ひねり無し)へ戻す。接地判定を持たないものは地上
			bool _isAir = _input.isChargeDashing;
			if (_input.hasGroundState) _isAir |= !_input.isGround;

			// 地上では進んでいる間だけ進行方向へ寄せる。止まっていれば今の向きのまま
			float _targetYaw = 0.0f;
			bool _hasTarget = false;
			if (_isAir)
			{
				_targetYaw = _bodyYaw;
				_hasTarget = true;
			}
			else
			{
				_hasTarget = CalcYawFromDir(_input.desiredVelocity, a_settings.minMoveSpeed, _targetYaw);
			}

			if (_hasTarget)
			{
				const float _t = std::clamp(a_settings.turnRate * a_ctx.dt, 0.0f, 1.0f);
				a_rState.legYaw = WrapAngle(a_rState.legYaw + WrapAngle(_targetYaw - a_rState.legYaw) * _t);
			}

			const float _deltaYaw = WrapAngle(a_rState.legYaw - _bodyYaw);
			if (std::abs(_deltaYaw) < 1e-4f) return;

			// ポーズへ
			const auto& _nodes = a_ctx.pModel->GetOriginalNodeVec();
			if (a_rPose.size() < _nodes.size()) return;

			const int _pivotIdx = a_settings.pivotNodeIndex;
			if (_pivotIdx < 0 || static_cast<size_t>(_pivotIdx) >= _nodes.size()) return;

			const int _parentIdx = _nodes[_pivotIdx].parent;
			const Math::Matrix _parentWorld = (_parentIdx >= 0) ? CalcWorld(_nodes, a_rPose, _parentIdx) : Math::Matrix::Identity();
			const Math::Matrix _pivotLocal = a_rPose[_pivotIdx].local;
			const Math::Matrix _pivotWorld = _pivotLocal * _parentWorld;

			float _det = 0.0f;
			const Math::Matrix _invParentWorld = _parentWorld.Invert(_det);
			if (!std::isfinite(_det) || _det == 0.0f) return;
			const Math::Matrix _invPivotWorld = _pivotWorld.Invert(_det);
			if (!std::isfinite(_det) || _det == 0.0f) return;

			// 腰の位置を中心に、モデル空間の Y 軸まわりに回す
			const Math::Vector3 _pivotPos = _pivotWorld.Translation();
			const Math::Matrix _toPivot = Math::Matrix::CreateTranslation(-_pivotPos);
			const Math::Matrix _fromPivot = Math::Matrix::CreateTranslation(_pivotPos);
			const Math::Matrix _turn = _toPivot * Math::Matrix::CreateFromYawPitchRoll(_deltaYaw, 0.0f, 0.0f) * _fromPivot;
			const Math::Matrix _turnInv = _toPivot * Math::Matrix::CreateFromYawPitchRoll(-_deltaYaw, 0.0f, 0.0f) * _fromPivot;

			a_rPose[_pivotIdx].local = _pivotWorld * _turn * _invParentWorld;

			// 上半身の根元は逆にひねって、機体の向きのまま残す(腰の直下にあるときだけ)
			const int _counterIdx = a_settings.counterNodeIndex;
			if (_counterIdx >= 0 && static_cast<size_t>(_counterIdx) < _nodes.size() && _nodes[_counterIdx].parent == _pivotIdx)
			{
				a_rPose[_counterIdx].local = a_rPose[_counterIdx].local * _pivotWorld * _turnInv * _invPivotWorld;
			}
		}

		//==================================================================================
		// 決まった構え(旧 StancePoseSystem)
		//==================================================================================

		/// <summary>構えを掛ける(効きを寄せてから、ボーンごとに関節の位置を中心に回してずらす)</summary>
		/// <param name="a_settings">設定</param>
		/// <param name="a_rState">状態(今の効き)</param>
		/// <param name="a_ctx">入力など</param>
		/// <param name="a_rPose">ポーズ</param>
		void ApplyFixedPose(const FixedPoseSettings& a_settings, FixedPoseState& a_rState, const PoseModifierContext& a_ctx, std::span<Resource::NodePoseMatrix> a_rPose)
		{
			// 目標の効き = 固定の効き × 効きのパラメーター
			float _goal = a_settings.weight;
			if (a_settings.weightParamHash != 0 && a_ctx.pParams && a_ctx.pParamSet)
			{
				const uint32_t _index = FindParamIndex(*a_ctx.pParams, a_settings.weightParamHash);
				const float _default = (_index != ANIMATOR_INVALID_INDEX) ? (*a_ctx.pParams)[_index].defaultFloat : 1.0f;
				_goal *= a_ctx.pParamSet->GetFloat(a_settings.weightParamHash, _default);
			}
			_goal = std::clamp(_goal, 0.0f, 1.0f);

			if (a_settings.blendRate > 0.0f && a_ctx.dt > 0.0f)
			{
				const float _step = a_settings.blendRate * a_ctx.dt;
				if (a_rState.currentWeight < _goal)	a_rState.currentWeight = (std::min)(a_rState.currentWeight + _step, _goal);
				else								a_rState.currentWeight = (std::max)(a_rState.currentWeight - _step, _goal);
			}
			else
			{
				a_rState.currentWeight = _goal;
			}

			const float _weight = a_rState.currentWeight;
			if (!(_weight > 0.0f)) return;

			const auto& _nodes = a_ctx.pModel->GetOriginalNodeVec();
			if (a_rPose.size() < _nodes.size()) return;

			for (const auto& _bone : a_settings.bones)
			{
				const int _nodeIdx = _bone.nodeIndex;
				if (_nodeIdx < 0 || static_cast<size_t>(_nodeIdx) >= _nodes.size()) continue;

				// X → Y → Z の順に掛けた回転を、効きの分だけ
				const Math::Vector3 _rad = _bone.rotationDeg * (DirectX::XM_PI / 180.0f) * _weight;
				const Math::Matrix _rot = Math::Matrix::CreateFromQuaternion(
					Math::Quaternion::CreateFromAxisAngle(Math::Vector3(1.0f, 0.0f, 0.0f), _rad.x) *
					Math::Quaternion::CreateFromAxisAngle(Math::Vector3(0.0f, 1.0f, 0.0f), _rad.y) *
					Math::Quaternion::CreateFromAxisAngle(Math::Vector3(0.0f, 0.0f, 1.0f), _rad.z));

				const int _parentIdx = _nodes[_nodeIdx].parent;
				const Math::Matrix _parentWorld = (_parentIdx >= 0) ? CalcWorld(_nodes, a_rPose, _parentIdx) : Math::Matrix::Identity();
				const Math::Matrix _world = Math::Matrix(a_rPose[_nodeIdx].local) * _parentWorld;

				float _det = 0.0f;
				const Math::Matrix _invParentWorld = _parentWorld.Invert(_det);
				if (!std::isfinite(_det) || _det == 0.0f) continue;

				// 関節の位置を中心に回し、ずらす
				const Math::Vector3 _jointPos = _world.Translation();
				const Math::Vector3 _offset = _bone.offset * _weight;
				const Math::Matrix _turn = Math::Matrix::CreateTranslation(-_jointPos) * _rot * Math::Matrix::CreateTranslation(_jointPos + _offset);

				a_rPose[_nodeIdx].local = _world * _turn * _invParentWorld;
			}
		}
	}

	//======================================================================================
	// 列を掛ける
	//======================================================================================
	void ApplyPoseModifiers(
		std::span<const PoseModifier> a_modifiers,
		std::vector<PoseModifierState>& a_rStates,
		const PoseModifierContext& a_ctx,
		std::span<Resource::NodePoseMatrix> a_rPose)
	{
		if (!a_ctx.pInput || !a_ctx.pModel || a_rPose.empty()) return;

		if (a_rStates.size() != a_modifiers.size()) a_rStates.resize(a_modifiers.size());

		for (size_t _i = 0; _i < a_modifiers.size(); ++_i)
		{
			const PoseModifier& _modifier = a_modifiers[_i];
			PoseModifierState& _rState = a_rStates[_i];

			// 種類が合わない状態(編集の直後など)は作り直す
			if (_rState.index() != _modifier.settings.index()) _rState = CreatePoseModifierState(_modifier);
			if (!_modifier.isEnabled) continue;

			// 種類ごとの計算へ振り分ける(種類を足して計算を書き忘れるとコンパイルエラーになる)
			struct Visitor
			{
				PoseModifierState& rState;
				const PoseModifierContext& ctx;
				std::span<Resource::NodePoseMatrix> pose;

				void operator()(const AdditivePoseSettings& a_settings) const { ApplyAdditivePose(a_settings, std::get<AdditivePoseState>(rState), ctx, pose); }
				void operator()(const LowerBodyTurnSettings& a_settings) const { ApplyLowerBodyTurn(a_settings, std::get<LowerBodyTurnState>(rState), ctx, pose); }
				void operator()(const FixedPoseSettings& a_settings) const { ApplyFixedPose(a_settings, std::get<FixedPoseState>(rState), ctx, pose); }
			};
			std::visit(Visitor{ _rState, a_ctx, a_rPose }, _modifier.settings);
		}
	}
}
