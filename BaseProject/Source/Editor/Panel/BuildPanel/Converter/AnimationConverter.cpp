#include "AssetConverterRegistry.h"
#include "ResourceSaveConverter.h"

#include "Engine/Resource/Data/Animation/Animation.h"
#include "Engine/Resource/Data/Animation/IO/AnimationIO.h"

namespace Editor::Build
{
	namespace
	{
		class AnimationConverter final : public ResourceSaveConverter<Engine::Resource::AnimationData>
		{
		public:
			AnimationConverter() : ResourceSaveConverter(".obanim") {}

		protected:
			bool Save(Engine::Resource::AnimationData& a_resource, const AssetConvertContext& a_context, std::string& a_outError) const override
			{
				(void)a_outError;
				Engine::Resource::AnimationIO::Write(a_context.filePath, a_resource);
				return true;
			}
		};
	}

	std::unique_ptr<IAssetConverter> CreateAnimationConverter()
	{
		return std::make_unique<AnimationConverter>();
	}
}
