#pragma once

#include "Engine/GameObject/BaseObject/BaseObject.h"

namespace App::Object::Garamge
{
	class AttachmentItem;

	/// <summary>
	/// アタッチメントポイントを選択した際に出てくるポイントに所属するアタッチメント一覧
	/// 
	/// 選択中アイテムは左上に斜めで帯が出て選択中とわかるようにする
	/// アイテムはホバーされると付け替えられ、性能と説明が出てくる。
	/// アイテムをクリックすると選択され装備中アイテムが変わる
	/// </summary>
	class AttachmentList : public Engine::GameObject::BaseObject
	{
	public:

	private:

		// 現在選択されているアイテム
		AttachmentItem* m_pCurrentItem = nullptr;

		// この項目が持つアタッチメントアイテムリスト
		std::vector<std::unique_ptr<AttachmentItem>> m_upAttatimentItems = {};

		// 選択する際の見た目
		Core::GUID m_listUI = {};				// ベースとなる部分のUI
		std::vector<Core::GUID> m_itemUIs = {};	// リストのアイテムごとのUI
	};
}