#include "GarageDecoration.h"

#include "Engine/ECS/Schedule/SystemContext.h"	// ObjectContext が運ぶサービス群
#include "Engine/Resource/Manager/ResourceManager/ResourceManager.h"

#include "Application/Object/Core/ObjectPicker.h"
#include "Application/Object/UI/Core/UIBase.h"

namespace App::Object::Garage
{
	//======================================================================================
	// 画像
	//======================================================================================
	void SetDecorationImage(Engine::GameObject::ObjectContext& a_context, const Core::GUID& a_uiGUID, const char* a_decoName, const Core::GUID& a_texGUID)
	{
		auto* _pUI = Picker::Find<UIBase>(a_context.pObjectManager, a_uiGUID);
		if (!_pUI) return;

		auto* _pSprite = _pUI->FindDecorationAs<Decoration::UISpriteElement>(a_decoName);
		if (!_pSprite) return;

		// 画像を付けていない矩形(板ポリ)には流し込まない
		auto& _opImage = _pSprite->RefImage();
		if (!_opImage) return;

		// 絵が無ければ飾りごと隠す(白い板が出ないように)
		_pSprite->SetVisible(a_texGUID.IsValid());
		if (_opImage->texGUID == a_texGUID && (!a_texGUID.IsValid() || _opImage->texRef.IsValid())) return;

		_opImage->texGUID = a_texGUID;
		_opImage->texRef = (a_texGUID.IsValid() && a_context.pServices && a_context.pServices->pResourceManager)
			? a_context.pServices->pResourceManager->RequestLoad<Engine::Resource::Texture>(a_texGUID)
			: Engine::Handle<Engine::Resource::Texture>();
	}

	//======================================================================================
	// 文字
	//======================================================================================
	void SetDecorationText(Engine::GameObject::ObjectContext& a_context, const Core::GUID& a_uiGUID, const char* a_decoName, const std::string& a_text)
	{
		auto* _pUI = Picker::Find<UIBase>(a_context.pObjectManager, a_uiGUID);
		if (!_pUI) return;

		if (auto* _pText = _pUI->FindDecorationAs<Decoration::UITextElement>(a_decoName)) _pText->SetValue(a_text);
	}

	//======================================================================================
	// 濃さ
	//======================================================================================
	void SetDecorationAlpha(Engine::GameObject::ObjectContext& a_context, const Core::GUID& a_uiGUID, const char* a_decoName, float a_alpha)
	{
		auto* _pUI = Picker::Find<UIBase>(a_context.pObjectManager, a_uiGUID);
		if (!_pUI) return;

		if (Decoration::UIDecorationElementBase* _pDeco = _pUI->FindDecoration(a_decoName))
		{
			Math::Color _color = _pDeco->GetColor();
			_color.a = a_alpha;
			_pDeco->SetColor(_color);
		}
	}

	float GetDecorationAlpha(Engine::GameObject::ObjectContext& a_context, const Core::GUID& a_uiGUID, const char* a_decoName, float a_default)
	{
		auto* _pUI = Picker::Find<UIBase>(a_context.pObjectManager, a_uiGUID);
		if (!_pUI) return a_default;

		Decoration::UIDecorationElementBase* _pDeco = _pUI->FindDecoration(a_decoName);
		return _pDeco ? _pDeco->GetColor().a : a_default;
	}

	//======================================================================================
	// 表示
	//======================================================================================
	void SetDecorationVisible(Engine::GameObject::ObjectContext& a_context, const Core::GUID& a_uiGUID, const char* a_decoName, bool a_isVisible)
	{
		auto* _pUI = Picker::Find<UIBase>(a_context.pObjectManager, a_uiGUID);
		if (!_pUI) return;

		if (Decoration::UIDecorationElementBase* _pDeco = _pUI->FindDecoration(a_decoName)) _pDeco->SetVisible(a_isVisible);
	}

	//======================================================================================
	// 棒 : 枠の左端から、割合の長さだけ伸ばす(どちらのピボットでも左端が揃うように置く)
	//======================================================================================
	void SetDecorationBar(Engine::GameObject::ObjectContext& a_context, const Core::GUID& a_uiGUID, const std::string& a_barName, const std::string& a_bgName, float a_ratio)
	{
		auto* _pUI = Picker::Find<UIBase>(a_context.pObjectManager, a_uiGUID);
		if (!_pUI) return;

		Decoration::UIDecorationElementBase* _pBar = _pUI->FindDecoration(a_barName);
		const Decoration::UIDecorationElementBase* _pBg = _pUI->FindDecoration(a_bgName);
		if (!_pBar || !_pBg) return;

		const float _width = _pBg->GetPixelSize().x * std::clamp(a_ratio, 0.0f, 1.0f);
		const float _left = _pBg->GetOffsetPos().x - _pBg->GetPixelSize().x * _pBg->GetPivot().x;
		_pBar->SetPixelSize({ _width, _pBar->GetPixelSize().y });
		_pBar->SetOffsetPos({ _left + _width * _pBar->GetPivot().x, _pBar->GetOffsetPos().y });
		_pBar->SetVisible(_width > 0.5f);
	}
}
