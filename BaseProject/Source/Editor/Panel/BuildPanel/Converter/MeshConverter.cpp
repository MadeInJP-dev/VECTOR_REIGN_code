#include "AssetConverterRegistry.h"
#include "ResourceSaveConverter.h"

#include "Engine/Resource/Data/Mesh/Mesh.h"
#include "Engine/Resource/Data/Mesh/IO/MeshIO.h"

namespace Editor::Build
{
	namespace
	{
		class MeshConverter final : public ResourceSaveConverter<Engine::Resource::Mesh>
		{
		public:
			MeshConverter() : ResourceSaveConverter(".obmesh") {}

		protected:
			bool Save(Engine::Resource::Mesh& a_resource, const AssetConvertContext& a_context, std::string& a_outError) const override
			{
				(void)a_outError;
				Engine::Resource::MeshIO::Write(a_context.filePath, a_resource);
				return true;
			}
		};
	}

	std::unique_ptr<IAssetConverter> CreateMeshConverter()
	{
		return std::make_unique<MeshConverter>();
	}
}
