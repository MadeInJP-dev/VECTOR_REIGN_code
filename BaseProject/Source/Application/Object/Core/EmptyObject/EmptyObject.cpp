#include "EmptyObject.h"

#include "Engine/EditorField/EditorField.h"

namespace App::Object
{
	//======================================================================================
	// アーカイブ
	//--------------------------------------------------------------------------------------
	// 区切りの中は並び順で読むので、足すときは末尾へ
	//======================================================================================
	void EmptyObject2D::Archive(Engine::Persistence::Archive& a_ar, Engine::GameObject::ObjectContext& /*a_context*/)
	{
		Engine::Persistence::ArchiveSection _section(a_ar, "EmptyObject2D");

		a_ar.Field("IsVisible", m_isVisible);

		// 色と置き場所(キーと並びは SpriteObject::ArchiveSprite)
		ArchiveSprite(a_ar);
	}

	//======================================================================================
	// インスペクター
	//--------------------------------------------------------------------------------------
	// 子へ伝わるものだけを出す。色・大きさ・ピボットは子へ伝わらず、見た目も無いので出さない
	//======================================================================================
	void EmptyObject2D::DrawInspector(Engine::GameObject::ObjectContext& /*a_context*/)
	{
		Engine::EditorField::Field("Visible", m_isVisible);
		Engine::EditorField::Tooltip("切ると、下にあるものをまとめて隠す(描かれず、押せなくなる)");

		Engine::EditorField::Line();

		Engine::EditorField::Field("PixelPos", m_transform.pixelPos, 1.0f);
		Engine::EditorField::Tooltip("下にあるものの原点。(0,0) なら子の位置は画面の座標のまま");

		Engine::EditorField::Field("Rotation", m_transform.rotation, 0.1f, -360.0f, 360.0f);
		if (m_transform.rotation >= 360.0f) m_transform.rotation -= 360.0f;
		if (m_transform.rotation <= -360.0f) m_transform.rotation += 360.0f;

		Engine::EditorField::Field("Scale", m_transform.scale, 0.01f, 0.0f);
		Engine::EditorField::Field("Layer", m_transform.layer, 0.1f);
		Engine::EditorField::Tooltip("下にあるものの Z順へ足される");

		// 親が居るときは画面での値も出しておく
		if (GetParentHandle().IsValid())
		{
			const Engine::GameObject::SpriteTransform _world = CalcWorldTransform();
			Engine::EditorField::HelpText("Screen : Pos(%.1f, %.1f) Rot %.1f Scale %.2f Layer %.1f",
				_world.pixelPos.x, _world.pixelPos.y, _world.rotation, _world.scale, _world.layer);
		}
	}
}
