#pragma once

#include "Application/Components/Camera/RadialBlurStateComponent.h"

namespace App::Component
{
	//==========================================================================================
	// RadialBlurComponent
	//
	// カメラに付ける、放射状ブラー(ラジアルブラー)の設定。
	//
	// blurCenter から外へ向かって絵を引きずり、スピード感を出す画面効果。
	// 引きずる長さは中心からの距離に比例するので、画面中央はほとんど動かず、
	// 端へ行くほど強く流れる。
	//
	//   中心からの距離が radius(UV) を超えたところから効き始め、
	//   falloff の傾きで 0 → 1 へ立ち上がる。
	//
	//------------------------------------------------------------------------------------------
	// 速度レスポンス
	//------------------------------------------------------------------------------------------
	// 強さは手で入れるのではなく、自機の速さから作る。
	// TPSカメラが既に「今どれくらい速いか」を 0..1 へ正規化した値
	// (TPSCameraStateComponent::currentSpeed01)を持っているので、それをそのまま使う。
	// 画角の広がり(fovBoost)と同じ元から効かせることで、両方の演出が足並みを揃える。
	//
	//   t        = speedThreshold から 1 の区間を 0..1 へ引き伸ばしたもの
	//   RadialBlurStateComponent::currentStrength → strengthAtSpeed * t へ responseRate でなまして寄る
	//
	// 実行時の値は RadialBlurStateComponent が持ち、書くのは RadialBlurSpeedSystem。
	// アクティブカメラの値を CameraSubmitSystem が GraphicsEngine へ送り、
	// RadialBlurPass が定数バッファとして受け取る。
	//==========================================================================================
	struct RadialBlurComponent
	{
		// ---- 設定(保存される) ----

		// ブラーの中心(UV : 画面左上が {0,0}、右下が {1,1})。既定は画面中央
		Math::Vector2 blurCenter	= { 0.5f, 0.5f };

		// サンプル数。多いほど滑らかだが重い
		int   sampleCount			= 12;

		// ここまで(中心からのUV距離)はボカさない。
		// 注視している真ん中まで流すと何も見えなくなるので必ず残す
		float radius				= 0.15f;

		// radius から先の効きの立ち上がり。大きいほど急に効く
		float falloff				= 2.0f;

		// ---- 速度レスポンス(保存される) ----

		// 速度に関係なく常に掛かる引きずり量(UV単位)。
		// 既定は 0。TPSカメラでないカメラで固定量を掛けたいときだけ使う
		float baseStrength			= 0.0f;

		// 全開(speed01 = 1)のときに baseStrength へ上乗せする量(UV単位)
		float strengthAtSpeed		= 0.22f;

		// 効き始める速さ(0..1)。これ以下ではまったく掛からない。
		// 巡航中にうっすら滲み続けると画面が汚いので、速いときだけ効かせる
		float speedThreshold		= 0.35f;

		// 強さそのものの追従レート(1秒あたりの指数減衰)。
		// speed01 は CameraSpeedResponseComponent の設定で既になまされているが、
		// ブラーの立ち上がりは画角とは別に詰めたいので独立して持つ。
		// 0 以下にすると速度レスポンスが止まる
		float responseRate			= 5.0f;

		// false なら流さずそのまま通す
		bool  enable				= false;

		/// <summary>シェーダーへ送るか。震えている間は enable が false でも掛ける</summary>
		bool IsActive(const RadialBlurStateComponent& a_state) const { return enable || a_state.IsShaking(); }

		/// <summary>実際にシェーダーへ送る引きずり量。切っているカメラは震えのぶんだけ</summary>
		float GetStrength(const RadialBlurStateComponent& a_state) const { return (enable ? baseStrength + a_state.currentStrength : 0.0f) + a_state.shakeStrength; }

		/// <summary>実際にシェーダーへ送る中心(UV)</summary>
		Math::Vector2 GetCenter(const RadialBlurStateComponent& a_state) const { return blurCenter + a_state.shakeCenterOffset; }
	};
}

template<>
struct Engine::ECS::ComponentTraits<App::Component::RadialBlurComponent>
{
	using Requires = Engine::ECS::RequireComponents<App::Component::RadialBlurStateComponent>;

	static void Archive(Engine::Persistence::Archive& a_ar, void* a_pData)
	{
		App::Component::RadialBlurComponent& _comp = Engine::EditorField::RefValue<App::Component::RadialBlurComponent>(a_pData);
		a_ar.Field("blurCenter",      _comp.blurCenter);
		a_ar.Field("sampleCount",     _comp.sampleCount);
		a_ar.Field("radius",          _comp.radius);
		a_ar.Field("falloff",         _comp.falloff);
		a_ar.Field("baseStrength",    _comp.baseStrength);
		a_ar.Field("strengthAtSpeed", _comp.strengthAtSpeed);
		a_ar.Field("speedThreshold",  _comp.speedThreshold);
		a_ar.Field("responseRate",    _comp.responseRate);
		a_ar.Field("enable",          _comp.enable);
	}

	static void Edit(CompEditContext& a_context)
	{
		App::Component::RadialBlurComponent& _comp = Engine::EditorField::RefValue<App::Component::RadialBlurComponent>(a_context.pData);

		Engine::EditorField::Field("RadialBlur Enable", _comp.enable);
		Engine::EditorField::Field("BlurCenter (UV)", _comp.blurCenter, 0.01f, 0.0f, 1.0f);
		Engine::EditorField::Tooltip("画面左上が 0,0 / 右下が 1,1");
		Engine::EditorField::Field("SampleCount", _comp.sampleCount, 1.0f, 1, 64);
		Engine::EditorField::Field("Radius (UV)", _comp.radius, 0.01f, 0.0f, 1.0f);
		Engine::EditorField::Tooltip("この内側はボカさない");
		Engine::EditorField::Field("Falloff", _comp.falloff, 0.1f, 0.0f, 32.0f);

		Engine::EditorField::Line();
		Engine::EditorField::HelpText("Speed Response");
		Engine::EditorField::Field("BaseStrength", _comp.baseStrength, 0.01f, 0.0f, 1.0f);
		Engine::EditorField::Tooltip("速度に関係なく常に掛かる量");
		Engine::EditorField::Field("StrengthAtSpeed", _comp.strengthAtSpeed, 0.01f, 0.0f, 1.0f);
		Engine::EditorField::Field("SpeedThreshold", _comp.speedThreshold, 0.01f, 0.0f, 1.0f);
		Engine::EditorField::Tooltip("これ以下の速さでは掛からない");
		Engine::EditorField::Field("ResponseRate", _comp.responseRate, 0.1f, 0.0f, 60.0f);
		Engine::EditorField::Tooltip("速さの基準は CameraSpeedResponseComponent の SpeedReference");
	}
};
