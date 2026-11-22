#pragma once

#include "Application/Object/Sequence/Stage/SceneSequence/SequenceActor.h"

#include "HumanoidBossBrain/HumanoidBossBrain.h"

namespace Engine::Resource
{
	class Prefab;
}

namespace App::Object
{
	/// <summary>
	/// 人型ボス(アーマードコア / オメガフェニックス型)の管理用クラス
	///
	/// ボスのプレハブを出し、人の代わりにスティックとボタンを操作する
	/// </summary>
	/// <remarks>
	/// 以前はボスのプレハブが BossParamsComponent を持ち、BossCombatIntentSystem と
	/// BossMissileSalvoSystem(ECS のシステム)が動かしていた。
	/// ボイドワーム(SwarmBossController)と同じく、ボスは「持ち主のオブジェクト」が束ねる形にそろえた。
	///
	/// ・作るのはプレイヤーの入力と同じもの(視点角・移動入力・ブースト入力・発射入力・狙点)だけで、
	///   動かすのは既存のシステム(RotationSystem / CharacterMovementSystem / RobotBoostSystem /
	///   AttachmentDispatchSystem → 撃ち方のシステム)。何を作るかは HumanoidBossBrain が決める。
	/// ・ミサイルは肩の武器(MissileFireComponent)へ一斉射を頼むだけ。撃ち出すのは MissileFireSystem。
	/// ・出したボスには ControllerDrivenTag を付ける。敵の自動射撃(EnemyShootIntentSystem)と
	///   プレイヤーの溜め撃ち(MissileSalvoSystem)が同じ入力を書かないようにするため。
	/// ・書くのはオブジェクトの更新(ECS の PostUpdate の後)。システムが読むのは次のフレーム。
	/// ・出したボスには TransientTag が付く(BuildSpawnInstanceData)ので、シーンには保存されない。
	/// ・SceneSequence のウェーブに載せると、そのウェーブが来るまで出ない(SequenceActor)。
	///   載せていなければ Awake で出る。戦い始めるのは出てから m_combatStartDelay 秒後
	///   (以前の SceneSequence の BossOrder の代わり)。
	/// </remarks>
	class HumanoidBossController final : public SequenceActor
	{
	public:

		//------------------------------------------------------------------------------------------
		// 初期化 / 更新
		//------------------------------------------------------------------------------------------
		void Awake(Engine::GameObject::ObjectContext& a_context) override;
		void Update(Engine::GameObject::ObjectContext& a_context) override;

		//------------------------------------------------------------------------------------------
		// シリアライズ / エディター
		//------------------------------------------------------------------------------------------
		void Archive(Engine::Persistence::Archive& a_ar, Engine::GameObject::ObjectContext& a_context) override;

		const char* GetEditorName() const override { return "HumanoidBossController"; }
		void DrawInspector(Engine::GameObject::ObjectContext& a_context) override;

		//------------------------------------------------------------------------------------------
		// シーケンスからの呼び出し(SequenceActor)
		//------------------------------------------------------------------------------------------
		void HoldAppear() override { m_isHoldAppear = true; }
		bool Appear(Engine::GameObject::ObjectContext& a_context) override { return Spawn(a_context); }

		// 出ていて、ボスのエンティティがまだ残っている(死亡から消えるまでの間も数える。
		// 以前プレハブをウェーブで出していたときと同じ数え方)
		bool IsAlive() const override { return m_isSpawned && m_isEntityAlive; }

		Math::Vector3 GetAppearPos() const override { return m_spawnPos; }

	private:

		//------------------------------------------------------------------------------------------
		// 生成
		//------------------------------------------------------------------------------------------
		// ボスのプレハブを出す。出し済みなら何もしない
		bool Spawn(Engine::GameObject::ObjectContext& a_context);

		//------------------------------------------------------------------------------------------
		// 行動
		//------------------------------------------------------------------------------------------
		// 判断の材料をボスと相手から集める
		HumanoidBossSense GatherSense(Engine::GameObject::ObjectContext& a_context) const;

		// 判断の結果をボスの入力へ書く
		void ApplyOrder(Engine::GameObject::ObjectContext& a_context, const HumanoidBossOrder& a_order);

		// 肩の武器へ一斉射を頼む(撃てない状況なら捨てる。次の間隔でまた頼むので取りこぼしにならない)
		void RequestMissileSalvo(Engine::GameObject::ObjectContext& a_context);

		// 死んだボスの入力を全部止める
		void StopInput(Engine::GameObject::ObjectContext& a_context);

	private:

		// ---- 設定(保存する) ----
		Core::GUID    m_prefabGUID = Core::DEFAULT_GUID;	// 出すボスのプレハブ
		Math::Vector3 m_spawnPos = { 0.0f, 0.0f, 0.0f };	// 出す位置(ワールド)
		float         m_spawnYaw = 0.0f;					// 出すときの向き(度)
		float         m_combatStartDelay = 0.0f;			// 出てから戦い始めるまで(秒)
		bool          m_isStartCombatOnAppear = true;		// 出たら(待ち時間の後に)戦い始める。切ると Start ボタンを押すまで待つ

		HumanoidBossBrain m_brain = {};						// 調整値と思考の状態

		// ---- 実行中(保存しない) ----
		Engine::Handle<Engine::Resource::Prefab> m_prefabRef = {};
		Engine::ECS::Entity m_entity = Engine::ECS::Limits::INVALID_ENTITY;	// 出したボス
		bool  m_isHoldAppear    = false;	// ウェーブに載っている : 呼ばれるまで出ない
		bool  m_isSpawned       = false;	// 出し済み
		bool  m_isEntityAlive   = false;	// 出したボスがまだワールドに居る
		bool  m_isCombatStarted = false;	// 戦闘中
		bool  m_isAutoStarted   = false;	// 出てからの自動の戦闘開始を済ませた
		bool  m_isDeadStopped   = false;	// 死んで入力を止めた
		float m_appearTime      = 0.0f;		// 出てからの時間(秒)
	};
}
