#include "AssetConverterRegistry.h"
#include "ResourceSaveConverter.h"

#include "Engine/Resource/Data/EffectAsset/EffectAsset.h"
#include "Engine/Resource/Data/EffectAsset/IO/EffectAssetIO.h"

namespace Editor::Build
{
	namespace
	{
		class EffectAssetConverter final : public ResourceSaveConverter<Engine::Resource::EffectAsset>
		{
		public:
			EffectAssetConverter() : ResourceSaveConverter(".obeffect") {}

		protected:
			bool Save(Engine::Resource::EffectAsset& a_resource, const AssetConvertContext& a_context, std::string& a_outError) const override
			{
				(void)a_outError;
				Engine::Resource::EffectAssetIO::Write(a_context.filePath, a_resource);
				return true;
			}
		};
	}

	std::unique_ptr<IAssetConverter> CreateEffectAssetConverter()
	{
		return std::make_unique<EffectAssetConverter>();
	}
}
