#pragma once

#include "Engine/GameObject/BaseObject/BaseObject.h"

namespace App::Object::Garamge
{
	class AttachmentPoint;

	/// <summary>
	/// 選択できるアタッチメント項目を管理するリストクラス
	/// </summary>
	class AttachmentPointList : public Engine::GameObject::BaseObject
	{
	public:

	private:

		// 登録されているアタッチメントポイントのリスト
		std::vector<AttachmentPoint*> m_pAttachmentPoints = {};
	};
}