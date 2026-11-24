#include "SpriteObject.h"

#include "Engine/EngineServices.h"
#include "Engine/MainEngine.h"
#include "Engine/Graphics/GraphicsEngine.h"
#include "Engine/EditorField/EditorField.h"
#include "Engine/GameObject/ObjectManager/ObjectManager.h"

namespace Engine::GameObject
{
	//======================================================================================
	// 置き場所
	//======================================================================================
	Math::Vector2 SpriteTransform::ToScreenPos(const Math::Vector2& a_localOffset) const
	{
		return pixelPos + RotateDeg(a_localOffset * scale, rotation);
	}

	bool SpriteTransform::ToLocalPos(const Math::Vector2& a_screenPos, Math::Vector2& a_outLocalOffset) const
	{
		constexpr float SCALE_EPSILON = 1e-6f;
		if (std::fabs(scale) < SCALE_EPSILON) return false;

		a_outLocalOffset = RotateDeg(a_screenPos - pixelPos, -rotation) / scale;
		return true;
	}

	// 1行目・2行目の回し方は RotateDeg と同じ向き
	Math::Matrix SpriteTransform::MakeMatrix() const
	{
		const float _rad = DirectX::XMConvertToRadians(rotation);
		const float _cos = std::cos(_rad) * scale;
		const float _sin = std::sin(_rad) * scale;

		return Math::Matrix(
			 _cos, _sin, 0.0f, 0.0f,
			-_sin, _cos, 0.0f, 0.0f,
			 0.0f, 0.0f, 1.0f, 0.0f,
			 pixelPos.x, pixelPos.y, layer, 1.0f);
	}

	SpriteTransform SpriteTransform::FromMatrix(const Math::Matrix& a_matrix)
	{
		SpriteTransform _transform = {};
		_transform.pixelPos = { a_matrix._41, a_matrix._42 };
		_transform.scale = std::sqrt(a_matrix._11 * a_matrix._11 + a_matrix._12 * a_matrix._12);
		_transform.rotation = DirectX::XMConvertToDegrees(std::atan2(a_matrix._12, a_matrix._11));
		_transform.layer = a_matrix._43;
		return _transform;
	}

	Math::Vector2 SpriteTransform::RotateDeg(const Math::Vector2& a_value, float a_degree)
	{
		if (a_degree == 0.0f) return a_value;

		const float _rad = DirectX::XMConvertToRadians(a_degree);
		const float _cos = std::cos(_rad);
		const float _sin = std::sin(_rad);

		return {
			a_value.x * _cos - a_value.y * _sin,
			a_value.x * _sin + a_value.y * _cos
		};
	}

	//======================================================================================
	// 矩形の内側か
	//--------------------------------------------------------------------------------------
	// GraphicsEngine::PushUIData がクアッドを組み立てるのと同じ式で軸を作り、
	// その軸へ射影した長さで判定する。回転もピボットもそのまま効く。
	// (判定用に別の値を持たせると「絵はここなのに押せない」ズレが必ず出るため、
	//  描画に渡すものと同じ値をそのまま受け取る形にしてある)
	//
	//   ローカル+X(画面右) を回したもの : ( cos,  sin)
	//   ローカル+Y(画面上) を回したもの : ( sin, -cos)
	//   クアッド中心 : ピボット位置 + R * ピボットからのずれ
	//======================================================================================
	bool SpriteTransform::IsPointInside(
		const Math::Vector2& a_point,
		const Math::Vector2& a_pixelPos,
		const Math::Vector2& a_pixelSize,
		const Math::Vector2& a_pivot,
		float a_rotationDeg,
		const Math::Vector2& a_hitPadding)
	{
		// 判定の半サイズ(余白ぶんを足す)
		const Math::Vector2 _half = {
			a_pixelSize.x * 0.5f + a_hitPadding.x,
			a_pixelSize.y * 0.5f + a_hitPadding.y
		};

		// 大きさが無ければ触りようがない
		if (_half.x <= 0.0f || _half.y <= 0.0f) return false;

		const float _rad = DirectX::XMConvertToRadians(a_rotationDeg);
		const float _cos = std::cos(_rad);
		const float _sin = std::sin(_rad);

		// ピボットからクアッド中心までのずれ(回転前)
		const Math::Vector2 _pivotOff = {
			(0.5f - a_pivot.x) * a_pixelSize.x,
			(0.5f - a_pivot.y) * a_pixelSize.y
		};

		// 回転はピボットを中心に行われる
		const Math::Vector2 _center = {
			a_pixelPos.x + (_pivotOff.x * _cos - _pivotOff.y * _sin),
			a_pixelPos.y + (_pivotOff.x * _sin + _pivotOff.y * _cos)
		};

		const Math::Vector2 _diff = { a_point.x - _center.x, a_point.y - _center.y };

		// 各軸へ射影した長さ(軸はどちらも単位ベクトル)
		const float _u = _diff.x * _cos + _diff.y * _sin;
		const float _v = _diff.x * _sin - _diff.y * _cos;

		return (std::fabs(_u) <= _half.x) && (std::fabs(_v) <= _half.y);
	}

	//======================================================================================
	// 画面での置き場所
	//--------------------------------------------------------------------------------------
	// 親の行列から親の置き場所を取り出し、自分の置き場所をその中へ置く。
	// 自分の行列ごと掛けて戻さないのは、回転の値(370度など入れた値)を
	// 丸めずにそのまま残すため。結果は CalcWorldMatrix を戻したものと同じになる
	//======================================================================================
	SpriteTransform SpriteObject::CalcWorldTransform() const
	{
		SpriteTransform _world = m_transform;
		_world.pixelPos = m_transform.pixelPos + m_runtimeOffset;

		const Math::Matrix _parentWorld = CalcParentWorldMatrix();

		// 置き場所を持たない親(進行役など)だけを辿ったときは何も変わらない
		if (_parentWorld == Math::Matrix::Identity()) return _world;

		const SpriteTransform _parent = SpriteTransform::FromMatrix(_parentWorld);
		_world.pixelPos = _parent.ToScreenPos(_world.pixelPos);
		_world.rotation = m_transform.rotation + _parent.rotation;
		_world.scale = m_transform.scale * _parent.scale;
		_world.layer = m_transform.layer + _parent.layer;
		return _world;
	}

	void SpriteObject::SetWorldPixelPos(const Math::Vector2& a_screenPos)
	{
		Math::Vector2 _localPos = a_screenPos;

		const Math::Matrix _parentWorld = CalcParentWorldMatrix();
		if (_parentWorld != Math::Matrix::Identity())
		{
			if (!SpriteTransform::FromMatrix(_parentWorld).ToLocalPos(a_screenPos, _localPos)) return;
		}

		// 実行中だけのずらしは保存しないので、置き場所には入れない
		m_transform.pixelPos = _localPos - m_runtimeOffset;
	}

	void SpriteObject::SetWorldPixelRect(const Math::Vector2& a_topLeft, const Math::Vector2& a_size)
	{
		m_transform.pixelSize = a_size;
		SetWorldPixelPos({
			a_topLeft.x + a_size.x * m_transform.pivot.x,
			a_topLeft.y + a_size.y * m_transform.pivot.y
		});
	}

	Math::Matrix SpriteObject::CalcParentWorldMatrix() const
	{
		const ObjectManager* _pManager = GetObjectManager();
		const BaseObject* _pParent = _pManager ? _pManager->GetBaseObject(GetParentHandle()) : nullptr;
		return _pParent ? _pParent->CalcWorldMatrix() : Math::Matrix::Identity();
	}

	//======================================================================================
	// 行列 : 子はこれに追従する
	//======================================================================================
	Math::Matrix SpriteObject::CalcLocalMatrix() const
	{
		SpriteTransform _local = m_transform;
		_local.pixelPos = m_transform.pixelPos + m_runtimeOffset;
		return _local.MakeMatrix();
	}

	//======================================================================================
	// 親が変わっても画面での置き場所を保つ
	//--------------------------------------------------------------------------------------
	// 画面での置き場所を古い親の中で求め、新しい親の中の値へ戻す。
	// 回転・倍率・Z順は差だけを足し引きする(親が回っていなければ入れた値がそのまま残る)
	//======================================================================================
	void SpriteObject::RebaseLocal(const Math::Matrix& a_oldParentWorld, const Math::Matrix& a_newParentWorld)
	{
		if (a_oldParentWorld == a_newParentWorld) return;

		const SpriteTransform _oldParent = SpriteTransform::FromMatrix(a_oldParentWorld);
		const SpriteTransform _newParent = SpriteTransform::FromMatrix(a_newParentWorld);

		const Math::Vector2 _screenPos = _oldParent.ToScreenPos(m_transform.pixelPos + m_runtimeOffset);

		Math::Vector2 _localPos = {};
		if (!_newParent.ToLocalPos(_screenPos, _localPos)) return;

		m_transform.pixelPos = _localPos - m_runtimeOffset;
		m_transform.rotation = m_transform.rotation + _oldParent.rotation - _newParent.rotation;
		m_transform.scale = m_transform.scale * _oldParent.scale / _newParent.scale;
		m_transform.layer = m_transform.layer + _oldParent.layer - _newParent.layer;
	}

	//======================================================================================
	// 保存
	//--------------------------------------------------------------------------------------
	// 区切りは派生が開く(UIBase は自分の項目とこの項目を1つの区切りに並べている)。
	// キー名と並びは保存済みのシーンと合わせること
	//======================================================================================
	void SpriteObject::ArchiveSprite(Persistence::Archive& a_ar)
	{
		a_ar.Field("Color", m_color);

		a_ar.Field("PosPixel", m_transform.pixelPos);
		a_ar.Field("SizePixel", m_transform.pixelSize);
		a_ar.Field("m_rotation", m_transform.rotation);
		a_ar.Field("m_pivot", m_transform.pivot);
		a_ar.Field("m_layer", m_transform.layer);
		a_ar.Field("m_scale", m_transform.scale);

		m_transform.editSize = m_transform.pixelSize;
	}

	//======================================================================================
	// エディター
	//======================================================================================
	bool SpriteObject::TryGetRenderSize(const ObjectContext& a_context, float& a_outW, float& a_outH)
	{
		if (!a_context.pServices || !a_context.pServices->pMainEngine) return false;

		const auto* _pGraphicsEngine = a_context.pServices->pMainEngine->RefGraphicsEngine();
		if (!_pGraphicsEngine) return false;

		a_outW = static_cast<float>(_pGraphicsEngine->GetRenderWidth());
		a_outH = static_cast<float>(_pGraphicsEngine->GetRenderHeight());
		return a_outW > 0.0f && a_outH > 0.0f;
	}

	void SpriteObject::DrawInspector(ObjectContext& a_context)
	{
		float _w = 0.0f;
		float _h = 0.0f;
		if (!TryGetRenderSize(a_context, _w, _h)) return;

		DrawSpriteInspector(_w, _h);
	}

	void SpriteObject::DrawSpriteInspector(float a_screenW, float a_screenH)
	{
		// 色 : 全体へ乗算で掛かる。畳まずに常に出しておく
		// (白い板ポリを1つ置いて、色だけで作り分けられるようにするため)
		EditorField::Field("Color", m_color);

		EditorField::Line();

		// 座標系
		EditorField::Field("PixelPos", m_transform.pixelPos, 1.0f);

		EditorField::Field("Rotation", m_transform.rotation, 0.1f, -360.0f, 360.0f);
		if (m_transform.rotation >= 360) m_transform.rotation -= 360;
		if (m_transform.rotation <= -360) m_transform.rotation += 360;

		if (EditorField::Field("Scale", m_transform.scale, 0.01f, 0.0f))
		{
			m_transform.pixelSize = m_transform.editSize * m_transform.scale;
		}
		if (EditorField::Field("PixelSize", m_transform.pixelSize, 1.0f, 0.0f, 8192.0f))
		{
			m_transform.editSize = m_transform.pixelSize / m_transform.scale;
		}
		EditorField::Tooltip("自分の矩形の大きさ(px)");

		// 初期化用ボタン
		if (EditorField::Button("RefreshTransform"))
		{
			m_transform.pixelPos = { a_screenW / 2.0f, a_screenH / 2.0f };
			m_transform.pixelSize = { a_screenW / 4, a_screenH / 4 };
			m_transform.rotation = 0.0f;
		}

		EditorField::Line();

		// ピボット : 正規化[0,1]。(0.5,0.5)=中心, (0,0)=左上, (1,1)=右下。
		// この点が PixelPos に配置され、回転の中心にもなる。
		EditorField::Field("Pivot (0-1)", m_transform.pivot, 0.01f, 0.0f, 1.0f);
		EditorField::Field("Layer", m_transform.layer, 0.1f);
		EditorField::Tooltip("重なり順。大きいほど手前(同じ値なら置いた順)");
	}

	//======================================================================================
	// ギズモ : シーンビュー上にドラッグ可能なハンドルを出してピクセル座標を編集する
	//======================================================================================
	bool SpriteObject::DrawGizmo(const ObjectGizmoContext& a_ctx, ObjectContext& a_context)
	{
		if (a_ctx.viewportSize.x <= 0.0f || a_ctx.viewportSize.y <= 0.0f) return false;

		float _w = 0.0f;
		float _h = 0.0f;
		if (!TryGetRenderSize(a_context, _w, _h)) return false;

		// ゲーム内ピクセル(左上原点) から シーンビュー上ピクセルへ。
		// ハンドルは画面でのピボット位置を指す(置き場所の値は親から見たものなので、親の行列を掛けてから)
		const Math::Vector2 _pixelPos = GetWorldPixelPos();

		Math::Vector2 _handle = {};
		_handle.x = a_ctx.viewportPos.x + (_pixelPos.x / _w) * a_ctx.viewportSize.x;
		_handle.y = a_ctx.viewportPos.y + (_pixelPos.y / _h) * a_ctx.viewportSize.y;

		// ギズモハンドルの半径 : ピクセル
		static const float HANDLE_RADIUS = 9.0f;

		// ドラッグ中はマウス位置からピクセル座標を逆算して更新
		Math::Vector2 _mouse = {};
		if (EditorField::ScreenHandle("##UIGizmo", _handle, HANDLE_RADIUS, _mouse))
		{
			const float _u = (_mouse.x - a_ctx.viewportPos.x) / a_ctx.viewportSize.x;	// 0..1
			const float _v = (_mouse.y - a_ctx.viewportPos.y) / a_ctx.viewportSize.y;	// 0..1
			SetWorldPixelPos({ std::clamp(_u * _w, 0.0f, _w), std::clamp(_v * _h, 0.0f, _h) });
		}

		return true;
	}
}
