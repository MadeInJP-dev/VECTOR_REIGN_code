#include "SceneSequence.h"

#include "Engine/ECS/Schedule/SystemContext.h"	// ObjectContext が運ぶサービス群
#include "Engine/ECS/World/World.h"
#include "Engine/Input/InputManager/InputManager.h"
#include "Engine/Graphics/DebugDraw/DebugDraw.h"
#include "Engine/EditorField/EditorField.h"
#include "Engine/Common/ColorConstants.h"

#include "Application/Components/Entity/SpawnerComponent.h"
#include "Application/Components/Combat/HealthComponent.h"
#include "Application/Utility/PrefabSpawnHelper.h"
#include "Application/WorldResource/WaveAnnounceResource.h"
#include "Application/Components/Input/PlayerControlTag.h"
#include "Application/WorldResource/GameDataResource.h"
#include "Application/WorldResource/DebugCommandResource.h"
#include "Application/Game/DebugKeys/DebugCommands.h"
#include "Application/Object/Core/ObjectPicker.h"
#include "SequenceActor.h"

#include "Engine/Scene/SceneManager/SceneManager.h"
#include "Engine/MainEngine.h"

//==========================================================================================
// SceneSequence のエディター : 出現位置のマーカー・ギズモ・インスペクター
//==========================================================================================
namespace App::Object
{
	namespace
	{
		// 出現位置マーカーの大きさ(m)
		constexpr float MARKER_SIZE = 1.0f;

		// 出し終えたウェーブのマーカー色(これから出るものと見分けるため落とした色)
		constexpr Math::Color DIMMED_COLOR = { 0.35f, 0.35f, 0.35f, 1.0f };
	}

	//======================================================================================
	// デバッグ描画 : ウェーブの基準位置と、そこからの出現位置・向きを出す
	//--------------------------------------------------------------------------------------
	// 出し終えたウェーブは灰色にして、これから出るものと見分けられるようにする。
	// ギズモで選んでいる点は白。
	//======================================================================================
	void SceneSequence::DrawSpawnMarker(Engine::GameObject::ObjectContext& a_context) const
	{
		if (!a_context.pServices) return;

		auto* _pDebugDraw = a_context.pServices->pDebugDraw;
		if (!_pDebugDraw) return;

		// 位置の十字(縦は上方向だけ伸ばして地面基準に見せる)
		auto _drawCross = [&](const Math::Vector3& a_pos, float a_size, const Math::Color& a_color)
			{
				_pDebugDraw->DrawLine(
					a_pos - Math::Vector3(a_size, 0.0f, 0.0f),
					a_pos + Math::Vector3(a_size, 0.0f, 0.0f), a_color);
				_pDebugDraw->DrawLine(
					a_pos - Math::Vector3(0.0f, 0.0f, a_size),
					a_pos + Math::Vector3(0.0f, 0.0f, a_size), a_color);
				_pDebugDraw->DrawLine(
					a_pos, a_pos + Math::Vector3(0.0f, a_size, 0.0f), a_color);
			};

		for (size_t _i = 0; _i < m_waves.size(); ++_i)
		{
			const Wave& _wave = m_waves[_i];

			const bool _isGizmoWave = (m_gizmoWaveIndex == static_cast<int>(_i));
			const Math::Color _baseColor = _wave.isSpawned ? DIMMED_COLOR : Math::Color(Engine::Color::GREEN);

			// ウェーブの基準位置は少し大きめに
			_drawCross(_wave.pos, MARKER_SIZE * 2.0f,
				(_isGizmoWave && m_gizmoSpawnIndex < 0) ? Math::Color(Engine::Color::WHITE) : _baseColor);

			for (size_t _s = 0; _s < _wave.spawnEntities.size(); ++_s)
			{
				const SpawnSettings& _settings = _wave.spawnEntities[_s];

				// 出現位置はウェーブからの相対
				const Math::Vector3 _pos = _wave.pos + _settings.pos;

				const bool _isGizmoSpawn =
					_isGizmoWave && (m_gizmoSpawnIndex == static_cast<int>(_s));
				const Math::Color _color = _isGizmoSpawn ? Math::Color(Engine::Color::WHITE) : _baseColor;

				_drawCross(_pos, MARKER_SIZE, _color);

				// ウェーブとのつながり
				_pDebugDraw->DrawLine(_wave.pos, _pos, _baseColor);

				// 向き
				Math::Vector3 _dir = { _settings.dir.x, 0.0f, _settings.dir.z };
				if (_dir.LengthSquared() > 1e-6f)
				{
					_dir.Normalize();
					_pDebugDraw->DrawLine(_pos, _pos + _dir * (MARKER_SIZE * 2.0f), Engine::Color::BLUE);
				}
			}

			// 呼び出すシーンのオブジェクト。位置は相手が持つので、ウェーブから線を引くだけ
			for (const Core::GUID& _guid : _wave.actorGUIDs)
			{
				const auto* _pActor = Picker::Find<SequenceActor>(a_context.pObjectManager, _guid);
				if (!_pActor) continue;

				const Math::Vector3 _pos = _pActor->GetAppearPos();
				_drawCross(_pos, MARKER_SIZE * 4.0f, _baseColor);
				_pDebugDraw->DrawLine(_wave.pos, _pos, _baseColor);
			}
		}
	}

	//======================================================================================
	// ギズモ : インスペクタで選んだ1点を動かす
	//--------------------------------------------------------------------------------------
	// ギズモは一度に1つの行列しか操作できないので、対象はインスペクタ側で選ぶ。
	// SetDrawlist / SetRect は呼び出し元(SceneViewPanel)が済ませてある。
	//======================================================================================
	bool SceneSequence::DrawGizmo(
		const Engine::GameObject::ObjectGizmoContext& a_ctx,
		Engine::GameObject::ObjectContext& /*a_context*/)
	{
		if (m_gizmoWaveIndex < 0) return false;
		if (static_cast<size_t>(m_gizmoWaveIndex) >= m_waves.size()) return false;

		Wave& _wave = m_waves[m_gizmoWaveIndex];

		// 動かす座標と、その座標が乗っている基準(ワールド)
		Math::Vector3* _pTargetPos = &_wave.pos;
		Math::Vector3  _origin     = {};

		if (m_gizmoSpawnIndex >= 0)
		{
			if (static_cast<size_t>(m_gizmoSpawnIndex) >= _wave.spawnEntities.size()) return false;

			_pTargetPos = &_wave.spawnEntities[m_gizmoSpawnIndex].pos;
			_origin     = _wave.pos;	// 出現位置はウェーブからの相対
		}

		const Math::Vector3 _worldPos = _origin + *_pTargetPos;

		Math::Matrix _mat = Math::Matrix::CreateTranslation(_worldPos);

		// Ctrl を押している間だけスナップ(エンティティ用ギズモと同じ操作感)
		const float _snap = Engine::EditorField::IsCtrlDown() ? 1.0f : 0.0f;

		if (Engine::EditorField::TranslateGizmo(a_ctx.viewMat, a_ctx.projMat, _mat, _snap))
		{
			// 保持しているのは相対座標なので、基準を引いてから書き戻す
			*_pTargetPos = Math::Vector3(_mat._41, _mat._42, _mat._43) - _origin;
		}

		return true;
	}

	//======================================================================================
	// インスペクター
	//======================================================================================
	void SceneSequence::DrawInspector(Engine::GameObject::ObjectContext& a_context)
	{
		Engine::EditorField::Value("Time", "%.2f", m_time);
		if (Engine::EditorField::Button("Reset Progress")) ResetProgress();

		Engine::EditorField::HelpText("Gizmo : select a position below (Ctrl to snap)");

		Engine::EditorField::Line();

		m_bgm.DrawInspector(a_context);

		Engine::EditorField::Line();

		DrawResultInspector(a_context);
		DrawPauseInspector(a_context);
		DrawWavesInspector(a_context);
	}

	// 決着(リザルトへの遷移)
	void SceneSequence::DrawResultInspector(Engine::GameObject::ObjectContext& a_context)
	{
		//----------------------------------------------------------------------
		// 決着(リザルトへの遷移)
		//----------------------------------------------------------------------
		if (Engine::EditorField::CollapsingHeader("Result", true))
		{
			Engine::EditorField::HelpText("負け : プレイヤーが倒された");
			Engine::EditorField::HelpText("勝ち : 生き残って全ウェーブを全滅させた(ボスも1ウェーブ)");

			Engine::EditorField::AssetField(
				*a_context.pServices,
				"Result Scene", Engine::Resource::EAssetType::Scene, m_resultSceneGUID);
			if (!m_resultSceneGUID.IsValid())
			{
				Engine::EditorField::HelpText("(未設定 : 決着しても移動しません)");
			}

			Engine::EditorField::Field("Clear Delay (s)", m_clearDelay, 0.1f, 0.0f, 60.0f);
			Engine::EditorField::Field("Dead Delay (s)", m_deadDelay, 0.1f, 0.0f, 60.0f);
			Engine::EditorField::Tooltip("決着してから移るまでの間(演出を見せる時間)");

			Engine::EditorField::Field("Result Overlay", m_isResultOverlay);
			Engine::EditorField::Tooltip("リザルトをこのシーンの上へ重ねる(止まった決着の瞬間を後ろに残す)。切ると切り替える");

			Engine::EditorField::Field("Clear Slow Scale", m_clearSlowScale, 0.01f, 0.0f, 1.0f);
			Engine::EditorField::Tooltip("勝った瞬間から時間の倍率をここまで落とす(1 でスローにしない)。スローの間は Clear Delay を実時間で数える");
			Engine::EditorField::Field("Clear Slow In Time (s)", m_clearSlowInTime, 0.05f, 0.0f, 10.0f);
			Engine::EditorField::Tooltip("倍率を落としきるまでの実時間");

			Engine::EditorField::Field("Reset On Start", m_isResetOnStart);
			Engine::EditorField::Tooltip("シーンの入り口でスコアとタイムを消す");

			// 実行中の状態は表示のみ
			Engine::EditorField::Line();
			const char* _resultName = "None";
			switch (m_result)
			{
			case App::Game::EGameResult::Clear:    _resultName = "Clear";    break;
			case App::Game::EGameResult::GameOver: _resultName = "GameOver"; break;
			default: break;
			}
			Engine::EditorField::Value("Result", "%s", _resultName);
			Engine::EditorField::Value("Timer", "%.2f", m_resultTimer);
			Engine::EditorField::Value("Cleared", "%d / %d", GetClearedWaveCount(), static_cast<int>(m_waves.size()));
			Engine::EditorField::Value("PlayerHit", "%s", m_isPlayerFound ? "found" : "not yet");
			Engine::EditorField::Value("Requested", "%s", m_isSceneRequested ? "yes" : "no");
		}
	}

	// ポーズ(重ねるシーン)
	void SceneSequence::DrawPauseInspector(Engine::GameObject::ObjectContext& a_context)
	{
		//----------------------------------------------------------------------
		// ポーズ(重ねるシーン)
		//----------------------------------------------------------------------
		if (Engine::EditorField::CollapsingHeader("Pause", true))
		{
			Engine::EditorField::HelpText("切り替えずに重ねるので、閉じれば続きから再開する");

			Engine::EditorField::AssetField(
				*a_context.pServices,
				"Pause Scene", Engine::Resource::EAssetType::Scene, m_pauseSceneGUID);
			if (!m_pauseSceneGUID.IsValid())
			{
				Engine::EditorField::HelpText("(未設定 : ポーズしません)");
			}

			Engine::EditorField::Field("Pause Action", m_pauseAction);
			Engine::EditorField::Tooltip("InputManager へ登録したアクション名(既定 : Esc)");

			Engine::EditorField::Value("Paused", "%s", m_isPauseRequested ? "yes" : "no");
		}

		Engine::EditorField::Line();
	}

	// ウェーブ1つぶん。消すボタンが押されたら true
	bool SceneSequence::DrawWaveInspector(Engine::GameObject::ObjectContext& a_context, size_t a_index)
	{
		Wave& _wave = m_waves[a_index];

		// ---- 基準位置 ----
		// ここを動かすと配下の出現位置(相対座標)がまとめて動く
		Engine::EditorField::Field("Wave Pos", _wave.pos, 0.1f);

		const bool _isGizmoWave =
			(m_gizmoWaveIndex == static_cast<int>(a_index)) && (m_gizmoSpawnIndex < 0);
		if (Engine::EditorField::RadioButton("Gizmo##wave", _isGizmoWave))
		{
			m_gizmoWaveIndex  = static_cast<int>(a_index);
			m_gizmoSpawnIndex = -1;
		}

		// ---- 出現条件 ----
		Engine::EditorField::Field("IsAnnihilation", _wave.isAnnihilation);
		Engine::EditorField::Tooltip(_wave.isAnnihilation ? "(after prev cleared)" : "(from scene start)");

		Engine::EditorField::Field("Timing", _wave.timing, 0.1f, 0.0f, 3600.0f);

		// ---- 進行状況 ----
		Engine::EditorField::HelpText("Spawned : %s / Alive : %d / Cleared : %s", _wave.isSpawned ? "yes" : "no", _wave.aliveCount, _wave.isCleared ? "yes" : "no");

		// ---- 出現させるエンティティ ----
		DrawSpawnListInspector(a_context, _wave, a_index);

		// ---- 呼び出すシーンのオブジェクト ----
		Engine::EditorField::Line();
		Engine::EditorField::HelpText("シーンに置いたボスなど。このウェーブまで出てこない(載せた後は読み直すと効く)");
		Picker::DrawList<SequenceActor>("Scene Actors", a_context.pObjectManager, _wave.actorGUIDs);

		Engine::EditorField::Line();
		return Engine::EditorField::DeleteButton("Remove Wave");
	}

	// ウェーブが出すエンティティの一覧(プレハブ・位置・向き)
	void SceneSequence::DrawSpawnListInspector(Engine::GameObject::ObjectContext& a_context, Wave& a_wave, size_t a_index)
	{
		if (Engine::EditorField::CreateButton("Add Spawn")) a_wave.spawnEntities.emplace_back();

		int _removeSpawnIndex = -1;

		for (size_t _s = 0; _s < a_wave.spawnEntities.size(); ++_s)
		{
			SpawnSettings& _settings = a_wave.spawnEntities[_s];

			Engine::EditorField::IDScope _spawnID(static_cast<int>(_s));
			Engine::EditorField::Line();

			// プレハブを選び直したらハンドルを捨てて解決し直させる
			if (Engine::EditorField::AssetField(
				*a_context.pServices,
				"Prefab", Engine::Resource::EAssetType::Prefab, _settings.spawnEntityGUID))
			{
				_settings.spawnPrefabHandle = {};
			}

			// 位置はウェーブからの相対
			Engine::EditorField::Field("Pos (relative)", _settings.pos, 0.1f);

			const bool _isGizmoSpawn =
				(m_gizmoWaveIndex == static_cast<int>(a_index)) &&
				(m_gizmoSpawnIndex == static_cast<int>(_s));
			if (Engine::EditorField::RadioButton("Gizmo##spawn", _isGizmoSpawn))
			{
				m_gizmoWaveIndex  = static_cast<int>(a_index);
				m_gizmoSpawnIndex = static_cast<int>(_s);
			}

			Engine::EditorField::Field("Dir", _settings.dir, 0.01f);
			Engine::EditorField::Tooltip("World : %.2f, %.2f, %.2f", a_wave.pos.x + _settings.pos.x, a_wave.pos.y + _settings.pos.y, a_wave.pos.z + _settings.pos.z);

			if (Engine::EditorField::DeleteButton("Remove Spawn")) _removeSpawnIndex = static_cast<int>(_s);
		}

		if (_removeSpawnIndex >= 0)
		{
			a_wave.spawnEntities.erase(
				a_wave.spawnEntities.begin() + _removeSpawnIndex);

			// 添え字がずれるのでギズモの対象は外す
			ClearGizmoTarget();
		}
	}

	// ウェーブの一覧
	void SceneSequence::DrawWavesInspector(Engine::GameObject::ObjectContext& a_context)
	{
		if (Engine::EditorField::CreateButton("Add Wave")) m_waves.emplace_back();

		int _removeWaveIndex = -1;

		for (size_t _i = 0; _i < m_waves.size(); ++_i)
		{
			Engine::EditorField::IDScope _id(static_cast<int>(_i));

			const std::string _label = "Wave " + std::to_string(_i);
			if (Engine::EditorField::CollapsingHeader(_label.c_str(), true))
			{
				if (DrawWaveInspector(a_context, _i)) _removeWaveIndex = static_cast<int>(_i);
			}
		}

		if (_removeWaveIndex >= 0)
		{
			m_waves.erase(m_waves.begin() + _removeWaveIndex);

			// ウェーブ番号がずれるので、出し済みの個体との対応も作り直す
			ResetProgress();
			ClearGizmoTarget();
		}
	}
}
