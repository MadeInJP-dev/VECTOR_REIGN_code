#pragma once

namespace App::Component
{
	//==========================================================================================
	// CameraFramingComponent
	//
	// カメラの画面の中での自機の収まり方(デッドゾーン・奥行き・構図の追従)の設定。カメラ本体に付ける。
	//
	// 自機が画面のデッドゾーン(中央付近の矩形)の中に居る間、カメラは追いかけない。
	// 枠から出たぶんだけカメラを平行移動させて、自機を枠の内側へ押し戻す。
	//
	// ・**カメラの向きは動かさない**。向きはマウス入力(LookAngle)だけで決まるので、
	//   自機がどう動いても照準がブレない。追従は位置の平行移動だけで行う。
	// ・デフォルトの構図(自機を画面のどこに置くか)を決めるのは注視点オフセット
	//   (CameraFocusTargetComponent::offsetPos)。デッドゾーンはその位置を中心にして
	//   「ここまでは外れてよい」という許容範囲を足すもの。
	// ・枠の大きさは NDC(画面中心が0、端が1)の半径で持つ。
	//     0.2 → 画面の左右中央 20% ぶんは自由に動ける
	//     0.0 → 常に追従(デッドゾーン無し)
	//   解像度が変わっても構図が変わらないよう、ピクセルではなく比率で持っている。
	//==========================================================================================
	struct CameraFramingComponent
	{
		// デッドゾーンの半径(NDC : 画面中心が 0、画面端が 1)
		Math::Vector2 halfExtents = { 0.22f, 0.16f };

		// 絶対に出したくないスクリーン領域
		Math::Vector2 screenHalf = { 0.95f,0.95f };

		// 枠から出たときに押し戻す速さ(1秒あたりの指数減衰レート)。
		// 大きいほどすぐ枠へ戻る。0 以下なら追従しない
		float followRate = 8.0f;

		// 自機がカメラから離れすぎ/近づきすぎたときに詰める距離の許容(m)。
		// 画面の枠では前後方向を直せないので、奥行きだけ別に持つ。
		// 0 以下なら奥行きは常に合わせにいく
		float depthTolerance = 1.5f;

		// 奥行きを詰める速さ(1秒あたりの指数減衰レート)
		float depthFollowRate = 6.0f;

		// 自機とカメラの奥行きの下限(m)。後ろへ速く動いても、これより近づく前にカメラを下げる。
		// 指数減衰の追従は速さに比例して遅れるので、ブーストやチャージで後ろへ下がると
		// カメラの直前まで詰まり、追い越してしまう。0 以下なら効かない
		float minCameraDistance = 3.5f;

		// 追従を止める距離(m)。ここを超えたらデッドゾーンを無視して一気に寄せる。
		// テレポートやリスポーンでカメラが置き去りになるのを防ぐ保険。0 以下なら無効
		float snapDistance = 30.0f;

		// 構図(注視点オフセット)の追従レート
		float lookAtRate = 12.0f;

		/// <summary>デッドゾーン領域をクランプして返す</summary>
		Math::Vector2 GetSafeHalfExtents() const
		{
			return {
				std::clamp(halfExtents.x, 0.0f, 1.0f),
				std::clamp(halfExtents.y, 0.0f, 1.0f)
			};
		}

		/// <summary>スクリーンデッドゾーンの領域をクランプして返す</summary>
		Math::Vector2 GetScreenHalfExtents() const
		{
			return {
				std::clamp(screenHalf.x, 0.0f, 1.0f),
				std::clamp(screenHalf.y, 0.0f, 1.0f)
			};
		}
	};
}

template<>
struct Engine::ECS::ComponentTraits<App::Component::CameraFramingComponent>
{
	static void Archive(Engine::Persistence::Archive& a_ar, void* a_pData)
	{
		App::Component::CameraFramingComponent& _comp = Engine::EditorField::RefValue<App::Component::CameraFramingComponent>(a_pData);
		a_ar.Field("halfExtents",     _comp.halfExtents);
		a_ar.Field("screenHalf",	  _comp.screenHalf);
		a_ar.Field("followRate",      _comp.followRate);
		a_ar.Field("depthTolerance",  _comp.depthTolerance);
		a_ar.Field("depthFollowRate", _comp.depthFollowRate);
		a_ar.Field("snapDistance",    _comp.snapDistance);
		a_ar.Field("lookAtRate",      _comp.lookAtRate);

		// 後から足したもの : 古いバイナリには無いので読まない(既定値のまま)
		if (!a_ar.IsLegacyLayout())
		{
			a_ar.Field("minCameraDistance", _comp.minCameraDistance);
		}
	}

	static void Edit(CompEditContext& a_context)
	{
		App::Component::CameraFramingComponent& _comp = Engine::EditorField::RefValue<App::Component::CameraFramingComponent>(a_context.pData);

		Engine::EditorField::Header("Dead Zone");
		Engine::EditorField::Field("HalfExtents (NDC)", _comp.halfExtents, 0.01f, 0.0f, 1.0f);
		Engine::EditorField::Tooltip("0 = 常に追従 / 1 = 画面端まで自由");
		Engine::EditorField::Field("FollowRate", _comp.followRate, 0.1f, 0.0f, 60.0f);

		Engine::EditorField::Field("スクリーン領域 (NDC)", _comp.screenHalf, 0.01f, 0.0f, 1.0f);
		Engine::EditorField::Tooltip("この領域からは機体が絶対に出ない");

		Engine::EditorField::Header("Depth");
		Engine::EditorField::Field("DepthTolerance (m)", _comp.depthTolerance, 0.1f, 0.0f);
		Engine::EditorField::Field("DepthFollowRate", _comp.depthFollowRate, 0.1f, 0.0f, 60.0f);
		Engine::EditorField::Field("MinCameraDistance (m)", _comp.minCameraDistance, 0.1f, 0.0f);
		Engine::EditorField::Tooltip("自機とカメラの奥行きの下限。後ろへ速く動いても、これより近づく前にカメラを下げる。0 で無効");

		Engine::EditorField::Header("Composition");
		Engine::EditorField::Field("LookAtRate", _comp.lookAtRate, 0.1f, 0.0f, 60.0f);
		Engine::EditorField::Tooltip("既定の構図は CameraFocusTargetComponent の OffsetPos");

		Engine::EditorField::Line();

		Engine::EditorField::Field("SnapDistance (m)", _comp.snapDistance, 0.5f, 0.0f);
		Engine::EditorField::Tooltip("これ以上離れたら枠を無視して一気に寄せます");
	}
};
