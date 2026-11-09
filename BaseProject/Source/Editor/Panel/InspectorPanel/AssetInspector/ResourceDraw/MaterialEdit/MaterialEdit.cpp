#include "MaterialEdit.h"

#include "Engine/EditorField/EditorField.inl"

#include "Editor/Panel/InspectorPanel/AssetInspector/AssetLink.h"
#include "Engine/Resource/Data/Material/IO/MaterialIO.h"

namespace Editor::Inspector
{
	//-----------------------------------------------------------------------------------------
	// マテリアルの編集・詳細表示
	//-----------------------------------------------------------------------------------------
	void MaterialEdit(EditorContext& a_editContext, Resource::Material* a_pMaterial)
	{
		if (!a_pMaterial) { return; }

		auto _guid = a_editContext.pAssetProp->guid;

		if (ImGui::Button("Save"))
		{
			auto _filePath = a_editContext.pServices->pAssetDatabase->GetFilePathFromGUID(_guid);
			Resource::MaterialIO::Write(_filePath, *a_pMaterial);
		}

		MaterialFields(a_editContext, *a_pMaterial, true);
	}

	//-----------------------------------------------------------------------------------------
	// マテリアルの入力欄
	//-----------------------------------------------------------------------------------------
	bool MaterialFields(EditorContext& a_editContext, Resource::Material& a_material, bool a_canRename)
	{
		bool _isChanged = false;

		if (a_canRename) _isChanged |= Engine::EditorField::Field("name", a_material.name);
		else Engine::EditorField::Value("name", "%s", a_material.name.c_str());
		Engine::EditorField::Value("Template", "%s", std::string(a_material.GetTemplate().name).c_str());
		Engine::EditorField::Line();
		_isChanged |= EditorField::FlagsField("AlphaMode", a_material.alphaMode);

		//------------------------------------------------------------------------------
		// 値 : 型紙の並びで、型に合わせた入力を出す
		//------------------------------------------------------------------------------
		Engine::EditorField::Line();
		const Resource::MaterialTemplate& _template = a_material.GetTemplate();
		auto& _values = a_material.RefValues();
		for (size_t _i = 0; _i < _values.size() && _i < _template.params.size(); ++_i)
		{
			const Resource::MaterialParamDesc& _desc = _template.params[_i];
			Math::Vector4& _value = _values[_i].value;
			const char* _label = _values[_i].name.c_str();
			switch (_desc.type)
			{
			case Resource::EMaterialParamType::Float:
				_isChanged |= Engine::EditorField::Field(_label, _value.x, 0.01f, _desc.minValue, _desc.maxValue);
				break;
			case Resource::EMaterialParamType::Vector3:
			{
				Math::Vector3 _v3 = { _value.x, _value.y, _value.z };
				if (Engine::EditorField::Field(_label, _v3, 0.01f, _desc.minValue, _desc.maxValue))
				{
					_value = { _v3.x, _v3.y, _v3.z, 0.0f };
					_isChanged = true;
				}
				break;
			}
			case Resource::EMaterialParamType::Color:
			{
				Math::Color _color = { _value.x, _value.y, _value.z, _value.w };
				if (Engine::EditorField::Field(_label, _color))
				{
					_value = { _color.r, _color.g, _color.b, _color.a };
					_isChanged = true;
				}
				break;
			}
			}
		}

		//------------------------------------------------------------------------------
		// テクスチャ : 枠ごとに選択・リンク・プレビュー
		//------------------------------------------------------------------------------
		Engine::EditorField::Line();
		for (auto& _texture : a_material.RefTextures())
		{
			if (!ImGui::CollapsingHeader(_texture.name.c_str())) continue;

			ImGui::PushID(_texture.name.c_str());
			_isChanged |= EditorField::AssetField<Resource::Texture>(
				*a_editContext.pServices,
				"Texture",
				_texture.guid,
				_texture.handle
			);
			DrawAssetLink(&a_editContext, "Texture :", _texture.guid);
			EditorField::Image(*a_editContext.pServices, _texture.handle, 256, 256);
			ImGui::PopID();
		}

		// 描画用の値は編集のたびに作り直す(描画は作っておいた値だけを読む)
		if (_isChanged) a_material.BuildRenderData();
		return _isChanged;
	}
}
