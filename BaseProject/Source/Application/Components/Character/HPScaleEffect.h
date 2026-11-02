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

		// 黒煙を出す箇所の数(pointCount のうちの先頭から)。
		// 煙は全箇所から少しずつ出すより、少ない箇所から途切れず出す方が煙の柱に見える
		int smokePointCount = 0;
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

		bool hasSmokeTrail = false;				// 煙の軌道をもう出したか
	};

	//==========================================================================================
	// 煙の軌道(HPScaleEffectComponent::smokeTrailGUID)のエフェクトに付ける印
	//
	// 遅延生成で ID が取れないので、軌道の側が親の死亡を見て自分で消える(HPScaleEffectSystem)。
	//==========================================================================================
	struct HPScaleSmokeTrailTag
	{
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

		// 黒煙の軌道 : 動いている間だけ、ミサイルのように線で残る(動いた距離で粒を出す)。
		// 黒煙を出す箇所に1つずつ付けっぱなしにする。止まっていれば何も出ない
		Core::GUID smokeTrailGUID = Core::DEFAULT_GUID;
		Engine::Handle<Engine::Resource::EffectAsset> smokeTrailHandle = {};

		// 火花
		Core::GUID sparkGUID = Core::DEFAULT_GUID;
		Engine::Handle<Engine::Resource::EffectAsset> sparkHandle = {};

		// 雷
		Core::GUID electricityGUID = Core::DEFAULT_GUID;
		Engine::Handle<Engine::Resource::EffectAsset> electricityHandle = {};

		//--------------------------------------------------------------------
		// パラメター
		//--------------------------------------------------------------------
		HPScaleEffectLevelParam damagedParam = { 2, 2.5f, 3.0f, 0.0f, 0 };
		HPScaleEffectLevelParam criticalParam = { 3, 1.5f, 2.0f, 2.6f, 1 };
		HPScaleEffectLevelParam severeParam = { 6, 0.5f, 0.8f, 1.2f, 3 };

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
		_resourceManager.ReleaseHandle(_comp.smokeTrailHandle);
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
		a_ar.Field("smokePointCount", a_param.smokePointCount);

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
		a_ar.Field("smokeTrailGUID", _comp.smokeTrailGUID);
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
		Engine::EditorField::Field("SmokePointCount", a_param.smokePointCount, 1.0f, 0, App::Component::MAX_HP_SCALE_EFFECT_POINTS);
		Engine::EditorField::Tooltip("(黒煙を出す箇所の数。PointCount のうちの先頭から)");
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
		Engine::EditorField::AssetField<Engine::Resource::EffectAsset>(
			_services, "SmokeTrail", "EffectAsset", _comp.smokeTrailGUID, _comp.smokeTrailHandle);
		Engine::EditorField::Tooltip("(動いている間だけ線で残る黒煙。EmitPerMeter で出すエフェクト)");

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
