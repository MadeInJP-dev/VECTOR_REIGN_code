#include "MaterialTemplate.h"

namespace Engine::Resource
{
	namespace
	{
		// StandardPBR の値 : 既定は今までの Material の初期値と同じ
		constexpr MaterialParamDesc STANDARD_PBR_PARAMS[] =
		{
			{ "BaseColor",	EMaterialParamType::Color,		{ 1.0f, 1.0f, 1.0f, 1.0f }, 0.0f, FLT_MAX },
			{ "Metallic",	EMaterialParamType::Float,		{ 0.0f, 0.0f, 0.0f, 0.0f }, 0.0f, 1.0f },
			{ "Roughness",	EMaterialParamType::Float,		{ 1.0f, 0.0f, 0.0f, 0.0f }, 0.0f, 1.0f },
			{ "Emissive",	EMaterialParamType::Vector3,	{ 1.0f, 1.0f, 1.0f, 0.0f }, 0.0f, FLT_MAX },
		};
		static_assert(std::size(STANDARD_PBR_PARAMS) == StandardPBR::PARAM_COUNT);

		// StandardPBR のテクスチャ : 無い枠は、掛けても値が変わらない単色にする
		constexpr MaterialTextureDesc STANDARD_PBR_TEXTURES[] =
		{
			{ "BaseColorTex",	TexColor::WHITE },
			{ "MetaRoughTex",	TexColor::ORM },
			{ "EmissiveTex",	TexColor::BLACK },
			{ "NormalTex",		TexColor::NORMAL },
		};
		static_assert(std::size(STANDARD_PBR_TEXTURES) == StandardPBR::TEXTURE_COUNT);

		// StandardPBR の ID(ファイルに書かれるので変えないこと)
		constexpr const char* STANDARD_PBR_GUID_STR = "6d7a1f20-0000-4000-8000-535444504252";
	}

	const MaterialTemplate& StandardPBR::GetTemplate()
	{
		static const MaterialTemplate TEMPLATE =
		{
			Core::GUID(STANDARD_PBR_GUID_STR),
			"StandardPBR",
			STANDARD_PBR_PARAMS,
			STANDARD_PBR_TEXTURES,
		};
		return TEMPLATE;
	}

	const MaterialTemplate* MaterialTemplates::Find(const Core::GUID& a_guid)
	{
		for (const MaterialTemplate* _pTemplate : GetAll())
		{
			if (_pTemplate->guid == a_guid) return _pTemplate;
		}
		return nullptr;
	}

	std::span<const MaterialTemplate* const> MaterialTemplates::GetAll()
	{
		static const MaterialTemplate* const TEMPLATES[] = { &StandardPBR::GetTemplate() };
		return TEMPLATES;
	}
}
