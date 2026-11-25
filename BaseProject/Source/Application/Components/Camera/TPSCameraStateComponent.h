#pragma once

namespace App::Component
{
	/// <summary>TPSカメラの実行時状態(Systems/Camera/TPS のシステムが毎フレーム更新する)</summary>
	struct TPSCameraStateComponent
	{
		// 注視点
		Math::Vector3 currentLookAtPos = { 0.0f, 0.0f, 0.0f };			// 注視点座標(オービット基準で相対座標で持つ) : 左手系
		Math::Vector3 lookAtPosWorld = { 0.0f, 0.0f, 0.0f };			// 注視点のワールド座標 : キャッシュ

		// カメラの位置と回転
		Math::Quaternion currentOrbit  = { 0.0f, 0.0f, 0.0f, 1.0f };	// 現在のオービット回転(Slerp補間用)

		// 現在の目標地点
		Math::Vector3 currentGoalPos  = { 0.0f, 0.0f, 0.0f };			// 現在の目標地点のワールド座標
		Math::Vector3 currentFramingOffset = { 0.0f, 0.0f, 0.0f };		// ピボットの自機からのずれ(カメラ空間)。デッドゾーンが書き、追従が今の向きでワールドへ戻す
		float currentPullBack = 0.0f;									// 現在の引き量(m)。速度に応じて伸びる

		// 速度レスポンスの実行時値(保存しない)
		float currentSpeed01  = 0.0f;	// 速度の正規化値(0..1)。引き/追従/画角の効きはすべてこれ基準
		float currentFovAdd   = 0.0f;	// 現在の画角の上乗せ(度)。CameraParamComponent.fovBoost へ入る

		// 地形との判定の実行時値(保存しない。CameraCollisionComponent の設定で動く)
		float currentCollisionPull		= -1.0f;	// 障害物のぶん自機へ寄せている量(m)。負 = まだ無い(次の判定で合わせる)
		float currentGroundLift			= 0.0f;		// 地面から押し上げている量(m)
		bool  isObstacleHit				= false;	// 自機とカメラの間に地形があるか
		bool  isGroundHit				= false;	// カメラの下に地面が見つかったか

		// デッドゾーンの結果(実行時の値。保存しない。確認用)
		Math::Vector2 currentNdc		= { 0.0f, 0.0f };	// いまの自機の画面位置(NDC)
		bool  isOutside					= false;	// 枠の外に出ているか

		// フェードの依頼(実行時の値。保存しない)。TPSCameraCollisionSystem が毎フレーム書き、ModelFadeSystem が
		// 該当するモデル(そのエンティティと子孫)の ModelComponent::fade をここへ寄せる。
		//   fadeTarget         : 追従先(自機)。距離で決めた playerFade を当てる
		//   fadeObstacles[k]   : 自機 → カメラのレイに掛かった地形。距離で決めた fadeObstacleValues[k] を当てる
		static constexpr uint32_t FADE_OBSTACLE_MAX = 4;
		Engine::ECS::Entity fadeTarget = Engine::ECS::Limits::INVALID_ENTITY;
		float playerFade = 1.0f;
		std::array<Engine::ECS::Entity, FADE_OBSTACLE_MAX> fadeObstacles = {};
		std::array<float, FADE_OBSTACLE_MAX> fadeObstacleValues = {};
		uint32_t fadeObstacleCount = 0;

		// 追従状態が一度でも作られたか。
		// 保存しないので、シーンをロードした直後の1フレーム目は必ずターゲットへスナップする
		// (原点から飛んでくるのを防ぐため)。
		bool isInitialized = false;
	};
}

template<>
struct Engine::ECS::ComponentTraits<App::Component::TPSCameraStateComponent>
{
	static void Archive(Engine::Persistence::Archive& a_ar, void* a_pData)
	{
		App::Component::TPSCameraStateComponent& _comp = Engine::EditorField::RefValue<App::Component::TPSCameraStateComponent>(a_pData);
		a_ar.Field("currentLookAt", _comp.currentLookAtPos);
		a_ar.Field("currentOrbit", _comp.currentOrbit);
	}

	static void Edit(CompEditContext& a_context)
	{
		App::Component::TPSCameraStateComponent& _comp = Engine::EditorField::RefValue<App::Component::TPSCameraStateComponent>(a_context.pData);

		// システムが毎フレーム上書きするので表示のみ
		Engine::EditorField::Value("LookAtCamera", "%.2f, %.2f, %.2f", _comp.currentLookAtPos.x, _comp.currentLookAtPos.y, _comp.currentLookAtPos.z);
		Engine::EditorField::Value("LookAtWorld", "%.2f, %.2f, %.2f", _comp.lookAtPosWorld.x, _comp.lookAtPosWorld.y, _comp.lookAtPosWorld.z);
		Engine::EditorField::Value("CurrentPivot", "%.2f, %.2f, %.2f", _comp.currentGoalPos.x, _comp.currentGoalPos.y, _comp.currentGoalPos.z);
		Engine::EditorField::Value("PullBack", "%.2f", _comp.currentPullBack);
		Engine::EditorField::Value("Speed01", "%.2f", _comp.currentSpeed01);
		Engine::EditorField::Value("FovAdd", "%.2f", _comp.currentFovAdd);
		Engine::EditorField::Value("CollisionPull", "%.2f (%s)", _comp.currentCollisionPull, _comp.isObstacleHit ? "hit" : "-");
		Engine::EditorField::Value("GroundLift", "%.2f (%s)", _comp.currentGroundLift, _comp.isGroundHit ? "hit" : "-");
		Engine::EditorField::Value("ScreenNDC", "%.2f, %.2f", _comp.currentNdc.x, _comp.currentNdc.y);
		Engine::EditorField::Value("Outside", "%s", _comp.isOutside ? "yes" : "no");
		Engine::EditorField::Value("PlayerFade", "%.2f", _comp.playerFade);
		for (uint32_t _k = 0; _k < _comp.fadeObstacleCount && _k < App::Component::TPSCameraStateComponent::FADE_OBSTACLE_MAX; ++_k)
		{
			Engine::EditorField::Value("ObstacleFade", "%llu : %.2f",
				static_cast<unsigned long long>(_comp.fadeObstacles[_k]), _comp.fadeObstacleValues[_k]);
		}
	}
};
