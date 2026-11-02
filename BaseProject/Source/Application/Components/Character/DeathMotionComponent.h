#pragma once

#include "Engine/Resource/Manager/ResourceManager/ResourceManager.h"
#include "Engine/Resource/Data/EffectAsset/EffectAsset.h"
#include "Engine/Resource/Data/Prefab/Prefab.h"
#include "Engine/EditorField/EditorField.h"
#include "Engine/EditorField/EditorField.inl"
#include "Engine/ECS/World/World.h"

namespace App::Component
{
	//==========================================================================================
	// キャラクターにつける死亡時モーションのコンポーネント(ばらばらに吹き飛ぶ)
	//
	// これがついたキャラクターは死亡時
	// 爆発して本体のモデルを消す(子の武器なども一緒に消える)
	// ↓
	// 部位のプレハブ(debrisGUID)を同じ位置と向きで生成する
	// ↓
	// プレハブの子(頭・腕・脚・胴)を親子から切り離し、それぞれ独立したエンティティとして飛ばす
	//
	// ・動かすのは DeathMotionSystem。死亡(HealthComponent.isDead)を見て 1 度だけ行う。
	// ・飛んだ後の物理は部位ごとの BallisticComponent(BallisticSystem)に任せる。
	//   重力・跳ね方・止まり方はプレハブの部位の側で決める。ここで書くのは初速と回転だけ。
	// ・部位の煙は部位の EffectAssetComponent。止まったら BallisticSystem が止める。
	// ・本体は消えないで残る(カメラや音の聞き手が追っているため)。見えないよう小さくして、
	//   死んだ位置に留める。リザルトへ移るまで残る。
	//   これを持つものは HealthComponent の releaseDelay では消えない(DeathReleaseSystem の対象外)。
	// ・敵のように黒くなって落ちるだけのものは SimpleDeathMotionComponent。
	//==========================================================================================
	struct DeathMotionComponent
	{
		// ---- 部位のプレハブ(保存) ----
		// 子が部位になる。ルートは生成しない(位置の基準になるだけ)
		Core::GUID debrisGUID = Core::DEFAULT_GUID;
		Engine::Handle<Engine::Resource::Prefab> debrisHandle = {};				// ランタイム用(Fixup が取る)

		// ---- 爆発(保存) ----
		Core::GUID explosionGUID = Core::DEFAULT_GUID;
		Engine::Handle<Engine::Resource::EffectAsset> explosionHandle = {};		// ランタイム用(Fixup が取る)
		float explosionScale = 1.0f;

		// ---- 吹き飛び(保存) ----
		// 向きは「部位全体の中心から、その部位へ」+ ランダム
		float blastSpeed = 8.0f; 		// 外へ飛ぶ速さ(m/秒)
		float blastSpeedJitter = 0.35f;	// 速さを部位ごとにばらす幅(±割合)
		float blastRandom = 0.5f;		// 向きに混ぜるランダムの強さ(0 で真っすぐ外へ)
		float blastUpSpeed = 7.0f;		// 上向きに足す速さ(m/秒)
		float spinMinDeg = 120.0f;		// 回転の速さの下限(度/秒)
		float spinMaxDeg = 540.0f;		// 回転の速さの上限(度/秒)

		// ---- ランタイム(保存しない) ----
		bool isDone = false;									// もう吹き飛んだ
		Math::Vector3 deathPos = { 0.0f, 0.0f, 0.0f };			// 死んだ位置(残った本体を留める)
		Math::Vector3 hiddenScale = { 1.0f, 1.0f, 1.0f };		// 消したときの大きさ
	};
}

template<>
struct Engine::ECS::ComponentTraits<App::Component::DeathMotionComponent>
{
	// コンポーネントはデストラクタが走らないので、参照を返すのはここの仕事
	static void Release(void* a_pData, const Engine::ECS::EngineServices& a_services)
	{
		App::Component::DeathMotionComponent& _comp = Engine::EditorField::RefValue<App::Component::DeathMotionComponent>(a_pData);
		auto& _resourceManager = *a_services.pResourceManager;

		_resourceManager.ReleaseHandle(_comp.debrisHandle);
		_resourceManager.ReleaseHandle(_comp.explosionHandle);
	}

	static void Archive(Engine::Persistence::Archive& a_ar, void* a_pData)
	{
		App::Component::DeathMotionComponent& _comp = Engine::EditorField::RefValue<App::Component::DeathMotionComponent>(a_pData);

		// ハンドルと進み具合はランタイム状態なので保存しない
		a_ar.Field("debrisGUID", _comp.debrisGUID);
		a_ar.Field("explosionGUID", _comp.explosionGUID);
		a_ar.Field("explosionScale", _comp.explosionScale);
		a_ar.Field("blastSpeed", _comp.blastSpeed);
		a_ar.Field("blastSpeedJitter", _comp.blastSpeedJitter);
		a_ar.Field("blastRandom", _comp.blastRandom);
		a_ar.Field("blastUpSpeed", _comp.blastUpSpeed);
		a_ar.Field("spinMinDeg", _comp.spinMinDeg);
		a_ar.Field("spinMaxDeg", _comp.spinMaxDeg);
	}

	static void Edit(CompEditContext& a_context)
	{
		App::Component::DeathMotionComponent& _comp = Engine::EditorField::RefValue<App::Component::DeathMotionComponent>(a_context.pData);
		auto& _services = *a_context.pWorld->RefEngineServices();

		Engine::EditorField::HelpText("死んだらモデルを消し、部位のプレハブの子をばらばらに吹き飛ばす");

		Engine::EditorField::Header("Debris");
		Engine::EditorField::AssetField<Engine::Resource::Prefab>(
			_services, "Prefab", "Prefab", _comp.debrisGUID, _comp.debrisHandle);
		Engine::EditorField::Tooltip("(子が部位になる。物理は子の BallisticComponent)");

		{
			Engine::EditorField::IDScope _id("Explosion");
			Engine::EditorField::Header("Explosion");
			Engine::EditorField::AssetField<Engine::Resource::EffectAsset>(
				_services, "Effect", "EffectAsset", _comp.explosionGUID, _comp.explosionHandle);
			Engine::EditorField::Field("Scale", _comp.explosionScale, 0.05f, 0.0f);
		}

		Engine::EditorField::Header("Blast");
		Engine::EditorField::Field("Speed", _comp.blastSpeed, 0.1f, 0.0f);
		Engine::EditorField::Tooltip("(部位全体の中心から外へ飛ぶ速さ m/秒)");
		Engine::EditorField::Field("SpeedJitter", _comp.blastSpeedJitter, 0.01f, 0.0f, 1.0f);
		Engine::EditorField::Tooltip("(速さを部位ごとにばらす幅。0.3 で ±30%)");
		Engine::EditorField::Field("Random", _comp.blastRandom, 0.01f, 0.0f);
		Engine::EditorField::Tooltip("(向きに混ぜるランダムの強さ。0 で真っすぐ外へ)");
		Engine::EditorField::Field("UpSpeed", _comp.blastUpSpeed, 0.1f);
		Engine::EditorField::Tooltip("(上向きに足す速さ m/秒)");
		Engine::EditorField::Field("SpinMin", _comp.spinMinDeg, 1.0f, 0.0f);
		Engine::EditorField::Field("SpinMax", _comp.spinMaxDeg, 1.0f, 0.0f);
		Engine::EditorField::Tooltip("(回転の速さ 度/秒。軸はランダム)");

		// 進み具合は表示のみ
		if (_comp.isDone) Engine::EditorField::ErrorText("Done");
		else Engine::EditorField::HelpText("Alive");
	}
};
