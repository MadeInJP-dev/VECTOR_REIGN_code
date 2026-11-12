#include "AssetConverterRegistry.h"
#include "ResourceSaveConverter.h"

#include "Engine/Resource/Data/AnimatorAsset/AnimatorAsset.h"
#include "Engine/Resource/Data/AnimatorAsset/IO/AnimatorAssetIO.h"
#include "Engine/Graphics/Animation/Animator/Animator.h"
#include "Engine/Graphics/Animation/Animator/IO/AnimatorIO.h"

namespace Editor::Build
{
	namespace
	{
		class AnimatorConverter final : public ResourceSaveConverter<Engine::Resource::AnimatorAsset>
		{
		public:
			AnimatorConverter() : ResourceSaveConverter(".obstet") {}

		protected:
			bool Save(Engine::Resource::AnimatorAsset& a_resource, const AssetConvertContext& a_context, std::string& a_outError) const override
			{
				(void)a_outError;
				Engine::Resource::AnimatorAssetIO::Write(a_context.filePath, a_resource, a_context.resourceManager);
				return true;
			}
		};

		// レイヤーを持つアニメーター(.ojanim → .obanim)
		class LayeredAnimatorConverter final : public ResourceSaveConverter<Engine::Graphics::Animation::Animator>
		{
		public:
			LayeredAnimatorConverter() : ResourceSaveConverter(".obanim") {}

		protected:
			bool Save(Engine::Graphics::Animation::Animator& a_resource, const AssetConvertContext& a_context, std::string& a_outError) const override
			{
				(void)a_outError;
				Engine::Graphics::Animation::AnimatorIO::Write(a_context.filePath, a_resource, a_context.resourceManager);
				return true;
			}
		};
	}

	std::unique_ptr<IAssetConverter> CreateAnimatorConverter()
	{
		return std::make_unique<AnimatorConverter>();
	}

	std::unique_ptr<IAssetConverter> CreateLayeredAnimatorConverter()
	{
		return std::make_unique<LayeredAnimatorConverter>();
	}
}
