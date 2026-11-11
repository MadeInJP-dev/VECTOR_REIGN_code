#pragma once
namespace App::Editor
{
	class CompEditHelper
	{
	public:
		/// <summary>
		/// 親エンティティのモデルからノードを取得
		/// </summary>
		/// <param name="a_editContext">コンテキスト</param>
		/// <param name="a_nodeNameHash">ノード名のハッシュ値</param>
		/// <param name="a_nodeIndex">ノードのインデックス</param>
		static void SelectParentModelNode(
			Engine::ECS::CompEditContext& a_editContext, 
			UINT& a_nodeNameHash,
			UINT& a_nodeIndex
		);

		/// <summary>
		/// 自身のモデルからノードを取得
		/// </summary>
		/// <param name="a_editContext">コンテキスト</param>
		/// <param name="a_nodeNameHash">ノード名のハッシュ値</param>
		/// <param name="a_nodeIndex">ノードのインデックス</param>
		static void SelectSelfModelNode(
			Engine::ECS::CompEditContext& a_editContext,
			UINT& a_nodeNameHash,
			UINT& a_nodeIndex
		);

		/// <summary>
		/// モデルからノードを取得
		/// </summary>
		/// <param name="a_editContext">コンテキスト</param>
		/// <param name="a_modelHandle">取得先モデルハンドル</param>
		/// <param name="a_nodeNameHash">ノード名のハッシュ値</param>
		/// <param name="a_nodeIndex">ノードのインデックス</param>
		static void SelectModelNode(
			Engine::ECS::CompEditContext& a_editContext,
			const Engine::Handle<Engine::Resource::Model>& a_modelHandle,
			UINT& a_nodeNameHash,
			UINT& a_nodeIndex
		);

		/// <summary>
		/// エンティティを番号で選び、GUID で持つ欄
		/// </summary>
		/// <param name="a_world">エンティティのいるワールド</param>
		/// <param name="a_label">欄の名前</param>
		/// <param name="a_inoutGUID">選んだエンティティの GUID</param>
		static void SelectEntityGUID(
			Engine::ECS::World& a_world,
			const char* a_label,
			Core::GUID& a_inoutGUID
		);
	};
}