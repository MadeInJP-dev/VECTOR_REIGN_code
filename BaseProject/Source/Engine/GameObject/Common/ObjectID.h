#pragma once

namespace Engine::GameObject
{
	struct ObjectID
	{
		uint32_t index = UINT32_MAX;
		uint32_t generation = 0;

		bool IsValid() const
		{
			return index != UINT32_MAX;
		}
	};
}