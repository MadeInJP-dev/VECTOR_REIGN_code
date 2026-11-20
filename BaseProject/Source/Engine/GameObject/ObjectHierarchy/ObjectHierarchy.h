#pragma once

#include "../Common/ObjectID.h"

namespace Engine::GameObject
{
	/// <summary>
	/// ゲームオブジェクトの親子関係を一括で管理するクラス
	/// </summary>
	class Hierarchy
	{
	public:

		// 親ごとのツリー構造ノード
		struct Node
		{
			ObjectID parent = {};				// 親ID
			std::vector<ObjectID> children;		// 子供ID
		};

	public:



	private:

		// 親子関係
		std::unordered_map<ObjectID, Node> m_nodes = {};

		// 更新順序
		std::vector<std::vector<ObjectID>> m_updateLayers = {};
	};
}