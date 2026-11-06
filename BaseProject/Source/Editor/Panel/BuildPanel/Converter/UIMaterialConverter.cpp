#include "AssetConverterRegistry.h"
#include "ResourceSaveConverter.h"

#include "Engine/Resource/Data/UIMaterial/UIMaterial.h"
#include "Engine/Resource/Data/UIMaterial/IO/UIMaterialIO.h"

namespace Editor::Build
{
	namespace
	{
		class UIMaterialConverter final : public ResourceSaveConverter<Engine::Resource::UIMaterial>
		{
		public:
			UIMaterialConverter() : ResourceSaveConverter(".obuimat") {}

		protected:
			bool Save(Engine::Resource::UIMaterial& a_resource, const AssetConvertContext& a_context, std::string& a_outError) const override
			{
				(void)a_outError;
				Engine::Resource::UIMaterialIO::Write(a_context.filePath, a_resource);
				return true;
			}
		};
	}

	std::unique_ptr<IAssetConverter> CreateUIMaterialConverter()
	{
		return std::make_unique<UIMaterialConverter>();
	}
}
