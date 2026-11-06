#include "AssetConverterRegistry.h"

#include "Engine/ECS/World/World.h"
#include "Engine/Resource/Data/EffectPrefab/EffectPrefab.h"
#include "Engine/Resource/Data/EffectPrefab/IO/EffectPrefabIO.h"

namespace Editor::Build
{
	namespace
	{
		// プレハブと同じく、今のシーンのワールドを借りて書き直す
		class EffectPrefabAssetConverter final : public IAssetConverter
		{
		public:
			Engine::Resource::EAssetType GetType() const override { return Engine::Resource::EAssetType::EffectPrefab; }
			std::string GetOutputExtension() const override { return ".obefprfb"; }

			bool Convert(AssetConvertContext& a_context, std::string& a_outError) const override
			{
				if (!a_context.pWorld)
				{
					a_outError = "ワールドがありません(シーンを開いてから変換してください)";
					return false;
				}

				Engine::Resource::EffectPrefab _prefab = Engine::Resource::EffectPrefabIO::Read(a_context.filePath, a_context.pWorld);
				Engine::Resource::EffectPrefabIO::Write(a_context.filePath, _prefab, a_context.pWorld);
				return true;
			}
		};
	}

	std::unique_ptr<IAssetConverter> CreateEffectPrefabConverter()
	{
		return std::make_unique<EffectPrefabAssetConverter>();
	}
}
