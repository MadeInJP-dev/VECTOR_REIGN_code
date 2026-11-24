#pragma once

namespace Engine::ECS
{
	struct Chunk;

	/// <summary>エンティティの住所</summary>
	struct EntityLocation
	{
		Chunk*		pChunk = nullptr;
		uint32_t	chunkIndex = 0;
	};
}
