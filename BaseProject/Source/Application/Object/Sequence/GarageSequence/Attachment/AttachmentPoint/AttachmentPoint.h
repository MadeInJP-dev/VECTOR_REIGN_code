#pragma once

#include "Engine/GameObject/BaseObject/BaseObject.h"

namespace App::Object::Garamge
{
	class AttachmentItem;

	/// <summary>
	/// この項目が選択された際のカメラの理想姿勢
	/// 
	/// これを目標値として移動する。選択中はこの姿勢のままで戻る際にはガレージシーケンスが持つ姿勢に移行する
	/// </summary>
	struct CameraState
	{
		Core::Math::Vector3 pos = {};				// 座標
		Core::Math::Quaternion rot = {};			// 回転

		float rate = 0.0f;							// この姿勢に来るまでの強さ
	};

	/// <summary>
	/// 選択できるアタッチメント項目
	/// 
	/// 項目に属するアタッチメント一覧と現在ついているものを管理する
	/// </summary>
	class AttachmentPoint : public Engine::GameObject::BaseObject
	{
	public:

	private:

		// 現在選択されているアイテム
		AttachmentItem* m_pCurrentItem = nullptr;

		// この項目が持つアタッチメントアイテムリスト
		std::vector<std::unique_ptr<AttachmentItem>> m_upAttatimentItems = {};

		// この項目が選択されたときのカメラの座標と姿勢
		CameraState m_cameraState = {};

		// 選択する際の見た目
		Core::GUID m_buttonUI = {};
	};
}