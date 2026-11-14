#pragma once

#include "Engine/GameObject/BaseObject/BaseObject.h"

namespace App::Object::Garage
{
	class AttachmentItem;

	/// <summary>
	/// 現在のホバーされているアタッチメントのパフォーマンスを出す。
	/// 
	/// 肩、手にもつアタッチメントごとにデータは違うので、ここでは表示する場所と配列を用意して、
	/// 詳細な情報は、アイテムごとに流し込まれて決める
	/// </summary>
	class PerformanceView : public Engine::GameObject::BaseObject
	{
	public:

	private:

		// 現在表示中のアイテム
		AttachmentItem* m_pHoverItem = nullptr;

		// 現在装備しているアイテム
		AttachmentItem* m_pCurrentItem = nullptr;
	};
}