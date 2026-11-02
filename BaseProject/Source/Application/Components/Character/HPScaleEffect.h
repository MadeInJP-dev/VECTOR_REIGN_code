#pragma once

#include "Engine/Resource/Manager/ResourceManager/ResourceManager.h"
#include "Engine/Resource/Data/EffectAsset/EffectAsset.h"
#include "Engine/EditorField/EditorField.h"
#include "Engine/EditorField/EditorField.inl"
#include "Engine/ECS/World/World.h"

namespace App::Component
{
	// ダメージレベル
	enum class EDamageLevel : uint8_t
	{
		Normal = 100,		// 100% ～ 75%	: 損傷エフェクトなし
		Damaged = 75,		//  75% ～ 50%	: 低頻度の火花、ビリビリとした雷
		Critical = 50,		//  50% ～ 30%	: 上記に追加で多少の黒煙
		Severe = 30		//  30% ～  0%	: 上記のものを高頻度かつ、継続的にだす
	};

	// エフェクトを同時に出す箇所の上限
	constexpr int MAX_HP_SCALE_EFFECT_POINTS = 8;

	// ダメージレベル1つ分の設定
	struct HPScaleEffectLevelParam
	{
		int pointCount = 0;					// エフェクトを出す箇所の数(モデルのノードからランダムに選ぶ)

		// 1箇所あたりの、出す間隔(秒)。0 なら出さない
		float sparkInterval = 0.0f;			// 火花
		float electricityInterval = 0.0f;	// 雷
		float smokeInterval = 0.0f;			// 黒煙
	};

	// エフェクトを出している箇所1つ分(実行中の値)
	struct HPScaleEffectPoint
	{
		int nodeIdx = 0;						// モデルのノード番号
		Math::Vector3 offsetDir = {};			// ノードからずらす向き(機体のローカル)

		// 次に出すまでの秒数
		float sparkTimer = 0.0f;
		float electricityTimer = 0.0f;
		float smokeTimer = 0.0f;
	};

	//==========================================================================================
	// キャラクターにつけるHP変化エフェクト
	//
	// HPの減り具合を電気や煙などを炊いて表現する
	//
	// ・動かすのは HPScaleEffectSystem。
	// ・出す場所の候補はモデルの追加設定(ModelOptionData::effectMeshNodeIndices)。
	//   モデルのインスペクターの Damage Effect Nodes で選ぶ。候補が無いモデルでは何も出ない。
	// ・ダメージレベルが上がるたびに、足りない箇所を候補からランダムに選んで足す。
	//   選んだ箇所はレベルが変わるまで同じ(同じ場所が壊れ続けて見えるように)。
	//==========================================================================================
	struct HPScaleEffectComponent
	{
		//--------------------------------------------------------------------
		// 各種エフェクト
		//--------------------------------------------------------------------
		// 黒煙
		Core::GUID smokeGUID = Core::DEFAULT_GUID;
		Engine::Handle<Engine::Resource::EffectAsset> smokeHandle = {};

		// 火花
		Core::GUID sparkGUID = Core::DEFAULT_GUID;
		Engine::Handle<Engine::Resource::EffectAsset> sparkHandle = {};

		// 雷
		Core::GUID electricityGUID = Core::DEFAULT_GUID;
		Engine::Handle<Engine::Resource::EffectAsset> electricityHandle = {};

		//--------------------------------------------------------------------
		// パラメター
		//--------------------------------------------------------------------
		HPScaleEffectLevelParam damagedParam = { 2, 2.5f, 3.0f, 0.0f };
		HPScaleEffectLevelParam criticalParam = { 3, 1.5f, 2.0f, 3.0f };
		HPScaleEffectLevelParam severeParam = { 6, 0.5f, 0.8f, 0.6f };

		float intervalJitter = 0.4f;		// 間隔をばらす幅(±割合)
		float pointOffset = 0.5f;			// ノードからずらす距離(m)。ボーンは機体の中にあるので、表面の近くまで出す
		float effectScale = 1.0f;			// エフェクト全体の大きさ

		//--------------------------------------------------------------------
		// 現在のダメージレベル
		//--------------------------------------------------------------------
		EDamageLevel damageLevel = EDamageLevel::Normal;

		//--------------------------------------------------------------------
		// エフェクトを出している箇所(実行中の値。保存しない)
		//--------------------------------------------------------------------
		std::array<HPScaleEffectPoint, MAX_HP_SCALE_EFFECT_POINTS> points = {};
		int pointCount = 0;
	};
}

template<>
struct Engine::ECS::ComponentTraits<App::Component::HPScaleEffectComponent>
{
	// コンポーネントはデストラクタが走らないので、参照を返すのはここの仕事
	static void Release(void* a_pData, const Engine::ECS::EngineServices& a_services)
	{
		App::Component::HPScaleEffectComponent& _comp = Engine::EditorField::RefValue<App::Component::HPScaleEffectComponent>(a_pData);
		auto& _resourceManager = *a_services.pResourceManager;

		_resourceManager.ReleaseHandle(_comp.smokeHandle);
		_resourceManager.ReleaseHandle(_comp.sparkHandle);
		_resourceManager.ReleaseHandle(_comp.electricityHandle);
	}

	static void ArchiveLevelParam(Engine::Persistence::Archive& a_ar, const char* a_name, App::Component::HPScaleEffectLevelParam& a_param)
	{
		if (!a_ar.BeginGroup(a_name)) return;

		a_ar.Field("pointCount", a_param.pointCount);
		a_ar.Field("sparkInterval", a_param.sparkInterval);
		a_ar.Field("electricityInterval", a_param.electricityInterval);
		a_ar.Field("smokeInterval", a_param.smokeInterval);

		a_ar.EndGroup();
	}

	static void Archive(Engine::Persistence::Archive& a_ar, void* a_pData)
	{
		App::Component::HPScaleEffectComponent& _comp = Engine::EditorField::RefValue<App::Component::HPScaleEffectComponent>(a_pData);

		// ハンドルと出している箇所はランタイム状態なので保存しない
		a_ar.Field("smokeGUID", _comp.smokeGUID);
		a_ar.Field("sparkGUID", _comp.sparkGUID);
		a_ar.Field("electricityGUID", _comp.electricityGUID);
		ArchiveLevelParam(a_ar, "damaged", _comp.damagedParam);
		ArchiveLevelParam(a_ar, "critical", _comp.criticalParam);
		ArchiveLevelParam(a_ar, "severe", _comp.severeParam);
		a_ar.Field("intervalJitter", _comp.intervalJitter);
		a_ar.Field("pointOffset", _comp.pointOffset);
		a_ar.Field("effectScale", _comp.effectScale);
	}

	static void EditLevelParam(const char* a_label, App::Component::HPScaleEffectLevelParam& a_param)
	{
		Engine::EditorField::IDScope _id(a_label);
		Engine::EditorField::Header(a_label);
		Engine::EditorField::Field("PointCount", a_param.pointCount, 1.0f, 0, App::Component::MAX_HP_SCALE_EFFECT_POINTS);
		Engine::EditorField::Tooltip("(エフェクトを出す箇所の数。モデルのノードからランダムに選ぶ)");
		Engine::EditorField::Field("SparkInterval", a_param.sparkInterval, 0.05f, 0.0f);
		Engine::EditorField::Tooltip("(1箇所あたりの間隔 秒。0 で出さない)");
		Engine::EditorField::Field("ElectricityInterval", a_param.electricityInterval, 0.05f, 0.0f);
		Engine::EditorField::Field("SmokeInterval", a_param.smokeInterval, 0.05f, 0.0f);
		Engine::EditorField::Tooltip("(煙の出している時間より短くすると途切れずに出続ける)");
	}

	static void Edit(CompEditContext& a_context)
	{
		App::Component::HPScaleEffectComponent& _comp = Engine::EditorField::RefValue<App::Component::HPScaleEffectComponent>(a_context.pData);
		auto& _services = *a_context.pWorld->RefEngineServices();

		Engine::EditorField::HelpText("体力の残りに応じて、モデルの Damage Effect Nodes から選んだ箇所にエフェクトを出す");

		Engine::EditorField::Header("Effect");
		Engine::EditorField::AssetField<Engine::Resource::EffectAsset>(
			_services, "Spark", "EffectAsset", _comp.sparkGUID, _comp.sparkHandle);
		Engine::EditorField::AssetField<Engine::Resource::EffectAsset>(
			_services, "Electricity", "EffectAsset", _comp.electricityGUID, _comp.electricityHandle);
		Engine::EditorField::AssetField<Engine::Resource::EffectAsset>(
			_services, "Smoke", "EffectAsset", _comp.smokeGUID, _comp.smokeHandle);

		EditLevelParam("Damaged (75%)", _comp.damagedParam);
		EditLevelParam("Critical (50%)", _comp.criticalParam);
		EditLevelParam("Severe (30%)", _comp.severeParam);

		Engine::EditorField::Header("Common");
		Engine::EditorField::Field("IntervalJitter", _comp.intervalJitter, 0.01f, 0.0f, 1.0f);
		Engine::EditorField::Tooltip("(間隔をばらす幅。0.4 で ±40%)");
		Engine::EditorField::Field("PointOffset", _comp.pointOffset, 0.01f, 0.0f);
		Engine::EditorField::Tooltip("(ノードからずらす距離 m。機体の表面の近くまで出す)");
		Engine::EditorField::Field("EffectScale", _comp.effectScale, 0.05f, 0.0f);

		// 進み具合は表示のみ
		Engine::EditorField::Value("Level", "%d", static_cast<int>(_comp.damageLevel));
		Engine::EditorField::Value("Points", "%d", _comp.pointCount);
	}
};
