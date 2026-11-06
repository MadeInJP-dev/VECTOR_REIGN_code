#include "AssetConverterRegistry.h"

#include "Engine/ECS/World/World.h"
#include "Engine/Resource/Data/Prefab/Prefab.h"
#include "Engine/Resource/Data/Prefab/IO/PrefabIO.h"

namespace Editor::Build
{
	namespace
	{
		// プレハブはコンポーネント名をワールドのメタ情報から引くので、今のシーンのワールドを借りて書き直す
		class PrefabAssetConverter final : public IAssetConverter
		{
		public:
			Engine::Resource::EAssetType GetType() const override { return Engine::Resource::EAssetType::Prefab; }
			std::string GetOutputExtension() const override { return ".obprfb"; }

			bool Convert(AssetConvertContext& a_context, std::string& a_outError) const override
			{
				if (!a_context.pWorld)
				{
					a_outError = "ワールドがありません(シーンを開いてから変換してください)";
					return false;
				}

				Engine::Resource::Prefab _prefab = Engine::Resource::PrefabIO::Read(a_context.filePath, a_context.pWorld);
				Engine::Resource::PrefabIO::Write(a_context.filePath, _prefab, a_context.pWorld);
				return true;
			}
		};
	}

	std::unique_ptr<IAssetConverter> CreatePrefabConverter()
	{
		return std::make_unique<PrefabAssetConverter>();
	}
}
