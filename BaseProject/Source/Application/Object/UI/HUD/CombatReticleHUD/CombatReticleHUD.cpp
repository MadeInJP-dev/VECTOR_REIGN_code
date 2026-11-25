#include "CombatReticleHUD.h"

#include "Engine/ECS/Schedule/SystemContext.h"	// ObjectContext が運ぶサービス群
#include "Engine/MainEngine.h"
#include "Engine/Graphics/GraphicsEngine.h"
#include "Engine/Resource/Manager/ResourceManager/ResourceManager.h"
#include "Engine/Resource/Manager/AssetDatabase/AssetDatabase.h"
#include "Engine/Common/ColorConstants.h"

#include "Engine/ECS/World/World.h"

#include "Application/WorldResource/PlayerHUDResource.h"

namespace App::Object
{
	namespace
	{
		// テスト用レティクルテクスチャのパス
		constexpr const char* RETICLE_TEXTURE_PATH = "Asset/Texture/Reticle/CombatReticle.png";

		// 溜めている間の回る速さ(度/秒。時計回り)
		constexpr float CHARGE_SPIN_SPEED = 72.0f;

		// 回る速さが目標へ寄る速さ(1/秒)。大きいほどすぐ回り出し、すぐ止まる
		constexpr float CHARGE_SPIN_RESPONSE = 6.0f;
	}

	void CombatReticleHUD::PostDeserialize(Engine::GameObject::ObjectContext& a_context)
	{
		// リソース周りはコンテキストが運んできたサービスを使う
		if (!a_context.pServices || !a_context.pServices->pAssetDatabase) return;

		// 既定のレティクルを1つ用意する。作るのは飾りを1つも持っていないときだけなので、
		// 保存された飾りを持つシーンでは何もしない
		if (m_decoration.GetElementCount() == 0)
		{
			auto& _reticle = AddDecoration<Decoration::UISpriteElement>();
			_reticle.SetName("Reticle");
			_reticle.SetPixelSize(m_transform.pixelSize);
			_reticle.RefImage().emplace().texGUID = a_context.pServices->pAssetDatabase->GetGUIDFromFilePath(RETICLE_TEXTURE_PATH);
		}
	}

	//======================================================================================
	// リソースの要求
	//======================================================================================
	void CombatReticleHUD::Awake(Engine::GameObject::ObjectContext& a_context)
	{
		UIBase::Awake(a_context);

		// 実体の到着は待たない。描画側が IsReady を見てスキップする
		RequestDecorationResources(a_context);
	}

	float CombatReticleHUD::CalcArtRadius() const
	{
		// 縦横で違う場合は小さい方。円としてはみ出さない側に合わせる
		const float _half = std::min(m_transform.pixelSize.x, m_transform.pixelSize.y) * 0.5f;
		return std::max(_half, 0.0f);
	}

	void CombatReticleHUD::Update(Engine::GameObject::ObjectContext& a_context)
	{
		// 飾りのアニメーションを進める
		UIBase::Update(a_context);

		m_hasReticle = false;

		auto* _pWorld = a_context.pWorld;
		if (!_pWorld) return;
		if (!_pWorld->HasResource<WorldResource::PlayerHUDResource>()) return;

		// 見た目の円は MissileLockComponent のもの(HUDGatherSystem が集めてある)。
		// ここからは書き込まない : 判定はゲーム側が持ち、UI は見た目を合わせるだけ
		const auto& _hud = _pWorld->GetResource<WorldResource::PlayerHUDResource>();
		if (!_hud.missileReticle.isValid) return;

		m_reticleCenter = _hud.missileReticle.center;
		m_reticleRadius = _hud.missileReticle.radius;
		m_hasReticle = true;

		UpdateSpin(_hud.isMissileCharging, a_context.dt);
	}

	//======================================================================================
	// 溜めている間の回転
	//--------------------------------------------------------------------------------------
	// 速さを目標(溜めている間は CHARGE_SPIN_SPEED、離したら 0)へ指数で寄せ、角度を進める。
	// 離した後は惰性で少し回ってから止まり、その向きのまま残る
	//======================================================================================
	void CombatReticleHUD::UpdateSpin(bool a_isCharging, float a_dt)
	{
		const float _target = a_isCharging ? CHARGE_SPIN_SPEED : 0.0f;
		const float _t = 1.0f - std::exp(-CHARGE_SPIN_RESPONSE * a_dt);
		m_spinSpeed += (_target - m_spinSpeed) * _t;

		m_spinAngle = std::fmod(m_spinAngle + m_spinSpeed * a_dt, 360.0f);
	}

	void CombatReticleHUD::Draw(Engine::GameObject::ObjectContext& a_context)
	{
		// 円が届いていない(プレイ中でない・プレイヤーが居ない)ときは置いたとおりに出す
		if (!m_hasReticle)
		{
			UIBase::Draw(a_context);
			return;
		}

		// アンカーに内接する円が、見た目の半径と同じ大きさになるよう拡大して描く
		Decoration::DrawOverride _override = {};
		_override.isUsePos = true;
		_override.pixelPos = m_reticleCenter;
		_override.rotationAdd = m_spinAngle;

		const float _artRadius = CalcArtRadius();
		if (_artRadius > 0.0f) _override.scale = m_reticleRadius / _artRadius;

		DrawDecorations(a_context, _override);
	}

	void CombatReticleHUD::DrawInspector(Engine::GameObject::ObjectContext& a_context)
	{
		UIBase::DrawInspector(a_context);

		Engine::EditorField::Header("Missile Lock");
		Engine::EditorField::HelpText("収集の円はプレイヤーの MissileLockComponent(ReticleRadius × ReticleScale)。ここは絵を合わせるだけ");

		Engine::EditorField::Value("ArtRadius", "%.1f px", CalcArtRadius());
		Engine::EditorField::Tooltip("置いたままの絵で、見た目の円に当たる半径(アンカーの PixelSize に内接)。\nプレイ中はこれが ReticleRadius と同じ大きさになるよう拡大して、画面中央へ出す");

		if (m_hasReticle)
		{
			Engine::EditorField::Value("ReticleRadius", "%.1f px", m_reticleRadius);
		}
	}
}
