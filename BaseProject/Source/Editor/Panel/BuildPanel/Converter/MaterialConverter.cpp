#include "AssetConverterRegistry.h"
#include "ResourceSaveConverter.h"

#include "Engine/Resource/Data/Material/Material.h"
#include "Engine/Resource/Data/Material/IO/MaterialIO.h"

namespace Editor::Build
{
	namespace
	{
		class MaterialConverter final : public ResourceSaveConverter<Engine::Resource::Material>
		{
		public:
			MaterialConverter() : ResourceSaveConverter(".obmtrl") {}

		protected:
			bool Save(Engine::Resource::Material& a_resource, const AssetConvertContext& a_context, std::string& a_outError) const override
			{
				(void)a_outError;
				Engine::Resource::MaterialIO::Write(a_context.filePath, a_resource);
				return true;
			}
		};
	}

	std::unique_ptr<IAssetConverter> CreateMaterialConverter()
	{
		return std::make_unique<MaterialConverter>();
	}
}
