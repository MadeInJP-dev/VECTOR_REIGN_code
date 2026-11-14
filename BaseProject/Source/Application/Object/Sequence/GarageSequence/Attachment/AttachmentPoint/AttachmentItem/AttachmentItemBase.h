#pragma once

#include "Engine/GameObject/BaseObject/BaseObject.h"

namespace App::Object::Garamge
{
	/// <summary>
	/// 選択できるアタッチメント
	/// 
	/// アタッチメントのプレハブ、性能表、説明を持つ
	/// </summary>
	class AttachmentItem : public Engine::GameObject::BaseObject
	{
	public:

	private:

		// リストに表示されるもの
		Core::GUID m_buttonUI = {};				// 選択欄 : 名前と写真を持つ

		// プレハブ
		Engine::Handle<Engine::Resource::Prefab> m_prefabHandle = {};
		
		// プレハブから抜き出したアタッチメントの性能
	};
}