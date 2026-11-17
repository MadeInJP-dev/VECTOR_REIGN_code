#include "InputMoveSystem.h"

#include "Engine/ECS/World/World.h"

#include "Application/Components/Movement/MoveIntentComponent.h"
#include "Application/Components/Movement/BoostIntentComponent.h"

#include "Application/Components/Input/PlayerControlTag.h"

#include "Application/Components/Movement/LookAngleComponent.h"

#include "Application/Game/Core/InputSettings.h"

namespace App::System
{
	void InputMoveSystem::Init(Engine::ECS::World& a_world)
	{
		a_world.ActiveTask<const Component::PlayerControlTag, Component::MoveIntentComponent, Component::LookAngleComponent, Component::BoostIntentComponent>(
			Engine::ECS::ESystemPhase::Input,
			"InputMoveSystem",
			[]
			(
				Engine::ECS::Chunk* /*a_pChunk*/,
				uint32_t a_count,
				const Engine::ECS::SystemContext& a_ctx,
				const Component::PlayerControlTag* /*a_tags*/,
				Component::MoveIntentComponent* a_moveIntentArray,
				Component::LookAngleComponent* a_playerLookArray,
				Component::BoostIntentComponent* a_boostArray
			)
			{
				Math::Vector3 _move = {};
				Math::Vector2 _inputMove = {};
				Math::Vector2 _look = {};

				// 移動
				_inputMove = a_ctx.pServices->pInputManager->GetAxisState(App::Game::EGameAction::Move);

				//--------------------------------------------------------------
				// 上下の入力
				//
				// 下向きは急降下(LCtrl)で、移動入力の Y に入れる。
				// 上昇(Space / パッドの X。アクション名は昔のまま ChargeBoost)は
				// 移動入力には入れず、BoostIntentComponent::isAscendIntent で渡す。
				// 移動入力の Y は CharacterMovementSystem が jumpPow で速度にするので、
				// そこへ入れると燃料が尽きても上がり続けてしまうため。
				// 上昇の推力と燃料は RobotBoostSystem が受け持つ。
				// 両方押したときは打ち消し合うので、どちらも入れない。
				//
				// 強さは「押しているか」だけで決めたいので IsHold で取る。
				// GetButtonState が返すのは EState のビットマスク
				// (Press=1 / Hold=2 / Release=4)なので、そのまま数値として使うと
				// 押している間は2倍、離したフレームには4倍の入力が入ってしまう。
				// (押したフレームは Press|Hold なので IsHold でも拾える)
				//--------------------------------------------------------------
				const bool _isAscendHold = a_ctx.pServices->pInputManager->IsHold(App::Game::EGameAction::ChargeBoost);
				const bool _isDiveHold = a_ctx.pServices->pInputManager->IsHold(App::Game::EGameAction::Down);

				const bool _isAscend = _isAscendHold && !_isDiveHold;
				const float _diveInput = (_isDiveHold && !_isAscendHold) ? 1.0f : 0.0f;

				_move = { _inputMove.x, -_diveInput, _inputMove.y };

				// ブースト
				bool _isHold = a_ctx.pServices->pInputManager->IsHold(App::Game::EGameAction::Boost);		// 押されっぱなし
				bool _isPress = a_ctx.pServices->pInputManager->IsPress(App::Game::EGameAction::Boost);		// 押した瞬間

				// 視点
				_look = a_ctx.pServices->pInputManager->GetAxisState(App::Game::EGameAction::Look);

				for (size_t _i = 0; _i < a_count; ++_i)
				{
					Component::LookAngleComponent& _lookComp = a_playerLookArray[_i];
					Component::MoveIntentComponent& _intentComp = a_moveIntentArray[_i];
					Component::BoostIntentComponent& _boostComp = a_boostArray[_i];

					_lookComp.Yaw += _look.x;
					_lookComp.Pitch += _look.y;
					_lookComp.Pitch = std::clamp(_lookComp.Pitch, -_lookComp.maxPitch, _lookComp.maxPitch);

					_intentComp.value = {};
					_intentComp.value = _move;

					_boostComp.isBoostTriger = _isPress;
					_boostComp.isBoostIntent = _isHold;
					_boostComp.isAscendIntent = _isAscend;

					// チャージダッシュは操作からは出さない(溜めの入力は書かない)。
					// ChargeDashComponent と ChargeDashSystem は、タイトルの走る背景
					// (TitleRunBackdrop)がダッシュ中の状態を直接立てて使うので残してある
				}
			}
		);
	}
}