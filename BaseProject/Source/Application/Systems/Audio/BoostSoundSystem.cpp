#include "BoostSoundSystem.h"

#include "Engine/ECS/World/World.h"

#include "Application/Components/Movement/BoostParamsComponent.h"
#include "Application/Components/Movement/BoostIntentComponent.h"
#include "Application/Components/Movement/BoostStateComponent.h"
#include "Application/Components/Effect/EffectPlayRequestComponent.h"

namespace App::System
{
	//==========================================================================================
	// BoostSoundSystem
	//
	// ブースト状態から音を鳴らす。ThrusterEffectSystem のサウンド版。
	//
	// 鳴らす中身は機体に付けたエフェクト(BoostAudio など)のサウンドパーツが持っているので、
	// ここが伝えるのは「ブーストしているか」だけ。再生 / 停止の切り替えで次のように鳴る。
	//
	//   噴射に入った瞬間 -> OnPlay の単発(始動音)と OnPlay のループ(継続音)
	//   噴射している間   -> ループが鳴り続ける
	//   噴射が終わった後 -> ループが止まり、OnStop の単発(終了音)が1回鳴る
	//   上昇中に吹かした -> 頭から鳴らし直す(始動音から。終了音は鳴らない)
	//
	// 起動・終了の判定は「推力が出ているか」の立ち上がり/立ち下がりだけで決める。
	// 入力の押下フラグを見ないので、プレイヤーでもボスでも、
	// 燃料切れで落ちた場合でも同じように鳴る。
	//
	// 始動音だけ・継続音だけといった組み合わせも、エフェクト側のパーツの有無で表現できる。
	//
	// ・対象はブースターを付けている機体自身(BoostParamsComponent を持つエンティティ)。
	//   ブースターの子エンティティのエフェクトは ThrusterEffectSystem が噴射の有無で切り替える。
	//   肩のブースターは移動・上昇でも点火するので、ブーストの間だけ鳴らしたい音を
	//   そちらに入れると鳴り方が変わってしまう。そのため音は機体自身のエフェクトに分けている。
	// ・機体自身にエフェクトを付けていない相手(ボスなど)は、クエリから外れて何もしない。
	//==========================================================================================
	void BoostSoundSystem::Init(Engine::ECS::World& a_world)
	{
		a_world.ActiveTask<const Component::BoostParamsComponent, const Component::BoostIntentComponent, const Component::BoostStateComponent, Component::EffectPlayRequestComponent>(
			Engine::ECS::ESystemPhase::PreUpdate,
			"BoostSoundSystem",
			[]
			(
				Engine::ECS::Chunk* /*a_pChunk*/,
				uint32_t a_count,
				const Engine::ECS::SystemContext& /*a_ctx*/,
				const Component::BoostParamsComponent* /*a_boostArray*/,			// 絞り込みにだけ使う
				const Component::BoostIntentComponent* /*a_boostIntentArray*/,	// 絞り込みにだけ使う
				const Component::BoostStateComponent* a_boostStateArray,
				Component::EffectPlayRequestComponent* a_requestArray
				)
			{
				for (size_t _i = 0; _i < a_count; ++_i)
				{
					// 実際に推力が出ているか。RobotBoostSystem が決めた値をそのまま使う。
					// 燃料切れで飛べないときや、移動の入力が無くてブーストが効かないときは鳴らない。
					// 上昇ボタンで上がっている間も噴射なので鳴る。
					// 燃料切れで落ちたときも、そのまま終了音まで流れる
					const bool _boosting = a_boostStateArray[_i].isBoosting;

					// 立ち上がり / 立ち下がりは EffectUpdateSystem が見て Play / Stop する
					a_requestArray[_i].isPlay = _boosting;

					// 上昇中は _boosting が立ったままで立ち上がりが起きず、ブーストを吹かしても
					// 始動音が鳴らなかった。ブーストボタンで吹かし始めた瞬間は頭から鳴らし直す
					a_requestArray[_i].isRestart = a_boostStateArray[_i].isThrustStart;
				}
			}
		);
	}
}
