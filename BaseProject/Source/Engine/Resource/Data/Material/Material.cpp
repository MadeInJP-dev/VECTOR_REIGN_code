#include "Material.h"

#include "Engine/Resource/Data/Texture/IO/TextureIO.h"
#include "Engine/Graphics/PipelineState/PSOKey.h"

namespace Engine::Resource
{
	namespace
	{
		/// <summary>
		/// 4成分の値を色として返す
		/// </summary>
		/// <param name="a_value">値</param>
		/// <returns>色</returns>
		Math::Color ToColor(const Math::Vector4& a_value)
		{
			return { a_value.x, a_value.y, a_value.z, a_value.w };
		}

		/// <summary>
		/// 4成分の値の頭3つを返す
		/// </summary>
		/// <param name="a_value">値</param>
		/// <returns>3成分</returns>
		Math::Vector3 ToVector3(const Math::Vector4& a_value)
		{
			return { a_value.x, a_value.y, a_value.z };
		}
	}

	Material::Material()
	{
		SetTemplate(StandardPBR::GetTemplate().guid);
	}

	void Material::Release()
	{
	}

	const MaterialTemplate& Material::GetTemplate() const
	{
		const MaterialTemplate* _pTemplate = MaterialTemplates::Find(m_templateGUID);
		return _pTemplate ? *_pTemplate : StandardPBR::GetTemplate();
	}

	void Material::SetTemplate(const Core::GUID& a_templateGUID)
	{
		const MaterialTemplate* _pTemplate = MaterialTemplates::Find(a_templateGUID);
		if (!_pTemplate)
		{
			if (a_templateGUID.IsValid())
			{
				ENGINE_WARNING("[Material] 知らない型紙なので StandardPBR にします : %s (%s)", a_templateGUID.String().c_str(), name.c_str());
			}
			_pTemplate = &StandardPBR::GetTemplate();
		}
		m_templateGUID = _pTemplate->guid;

		// 値 : 型紙の並びに作り直し、名前が同じものは引き継ぐ
		std::vector<MaterialValue> _values = {};
		_values.reserve(_pTemplate->params.size());
		for (const MaterialParamDesc& _desc : _pTemplate->params)
		{
			MaterialValue _value = { std::string(_desc.name), _desc.defaultValue };
			for (const MaterialValue& _old : m_values)
			{
				if (_old.name == _desc.name) { _value.value = _old.value; break; }
			}
			_values.push_back(std::move(_value));
		}
		m_values = std::move(_values);

		// テクスチャ : 同じく作り直して引き継ぐ
		std::vector<MaterialTexture> _textures = {};
		_textures.reserve(_pTemplate->textures.size());
		for (const MaterialTextureDesc& _desc : _pTemplate->textures)
		{
			MaterialTexture _texture = { std::string(_desc.name), {}, {} };
			for (const MaterialTexture& _old : m_textures)
			{
				if (_old.name == _desc.name) { _texture.guid = _old.guid; _texture.handle = _old.handle; break; }
			}
			_textures.push_back(std::move(_texture));
		}
		m_textures = std::move(_textures);
	}

	void Material::SetValue(uint32_t a_index, const Math::Vector4& a_value)
	{
		if (a_index < m_values.size()) m_values[a_index].value = a_value;
	}

	void Material::SetTextureGUID(uint32_t a_index, const Core::GUID& a_guid)
	{
		if (a_index < m_textures.size()) m_textures[a_index].guid = a_guid;
	}

	void Material::ResolveReferences(const ResourceBuildContext& a_ctx)
	{
		const MaterialTemplate& _template = GetTemplate();
		for (size_t _i = 0; _i < m_textures.size() && _i < _template.textures.size(); ++_i)
		{
			m_textures[_i].handle = TextureIO::LoadTexture(m_textures[_i].guid, _template.textures[_i].defaultColor, &a_ctx);
		}
		BuildRenderData();
	}

	void Material::BuildRenderData()
	{
		MaterialRenderData _data = {};

		// 今の型紙は StandardPBR だけ。型紙を増やすときは、型紙ごとに詰め方を選ぶ
		if (m_values.size() >= StandardPBR::PARAM_COUNT)
		{
			_data.baseColor	= ToColor(m_values[StandardPBR::BASE_COLOR].value);
			_data.metallic	= m_values[StandardPBR::METALLIC].value.x;
			_data.roughness	= m_values[StandardPBR::ROUGHNESS].value.x;
			_data.emissive	= ToVector3(m_values[StandardPBR::EMISSIVE].value);
		}
		for (size_t _i = 0; _i < m_textures.size() && _i < StandardPBR::TEXTURE_COUNT; ++_i)
		{
			_data.textures[_i] = m_textures[_i].handle;
		}

		// PSO に効く印 : 今までどおり、アルファで抜くものだけ
		_data.alphaMode = alphaMode;
		if (alphaMode == EAlpha::Mask)
		{
			_data.permutationFlags |= static_cast<uint32_t>(Graphics::EShaderPermutationFlags::AlphaMasked);
		}

		m_renderData = _data;
	}

	//======================================================================================
	// 保存・読み込み
	//--------------------------------------------------------------------------------------
	// 値とテクスチャは名前つきの配列で書く。型紙の並びが変わっても名前で引き継げる。
	// 読んだあとは型紙の並びに並べ直し、足りないものは既定値にする
	//======================================================================================
	bool Material::Archive(Persistence::Archive& a_ar)
	{
		uint32_t _format = a_ar.IsSaving() ? FORMAT_ID : 0;
		a_ar.Field("Format", _format);
		if (a_ar.IsLoading() && _format != FORMAT_ID) return false;

		a_ar.StringField("MaterialName", name);
		a_ar.Field("Template", m_templateGUID);
		a_ar.Field("AlphaMode", alphaMode);

		size_t _valueCount = m_values.size();
		if (a_ar.BeginArray("Values", _valueCount))
		{
			if (a_ar.IsLoading()) m_values.resize(_valueCount);
			for (size_t _i = 0; _i < _valueCount; ++_i)
			{
				if (!a_ar.BeginObject(_i)) continue;
				a_ar.StringField("Name", m_values[_i].name);
				a_ar.Field("Value", m_values[_i].value);
				a_ar.EndObject();
			}
			a_ar.EndArray();
		}

		size_t _textureCount = m_textures.size();
		if (a_ar.BeginArray("Textures", _textureCount))
		{
			if (a_ar.IsLoading()) m_textures.resize(_textureCount);
			for (size_t _i = 0; _i < _textureCount; ++_i)
			{
				if (!a_ar.BeginObject(_i)) continue;
				a_ar.StringField("Name", m_textures[_i].name);
				a_ar.Field("GUID", m_textures[_i].guid);
				a_ar.EndObject();
			}
			a_ar.EndArray();
		}

		if (a_ar.IsLoading())
		{
			SetTemplate(m_templateGUID);
			BuildRenderData();
		}
		return true;
	}
}
