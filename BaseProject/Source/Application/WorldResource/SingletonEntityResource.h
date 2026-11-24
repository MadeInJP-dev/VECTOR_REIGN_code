#pragma once

#include "Application/Editor/CompEditHelper/CompEditHelper.h"

namespace App::WorldResource
{
	//==========================================================================================
	//
	// ワールドに1つしか居ない役のエンティティを覚えておくワールドリソース。
	//
	// 「そのフレームの主役はどれか」をタグで表していたころは、
	// 使う側が毎回 ForEach でタグ付きのエンティティを探し直していた。
	// 探し方(クエリの条件)が使う側ごとにばらけるので、
	// 条件を1つ足し忘れただけで「片方のシステムだけ別のカメラを見ている」が起きる。
	//
	// ここに1本だけ答えを置き、決める係(CameraStartSystem など)が変わるときだけ書く。
	// 使う側は entity を受け取って RefData で引くだけにする。
	//
	// ・ここに入るのは「役」であって「持ち物」ではない。
	//   種類が増えたらメンバーを足していく(メインカメラ、プレイヤー…)。
	// ・エンティティは消えることがあるので、引く前に必ず
	//   IsAliveEntity / HasComponent を通すこと。
	//   前フレームに死んだ相手の添え字がそのまま残っている場合がある。
	//
	//==========================================================================================
	struct SingletonEntityResource
	{
		//======================================================================================
		// メインカメラ
		//--------------------------------------------------------------------------------------
		// 画面を映しているカメラ。CameraStartSystem が mainCameraGUID から決める。
		// ゲーム中に切り替えるときは mainCamera だけを書き換える(GUID はシーン開始時の指定なので触らない)。
		// カメラが居ないシーンや、シーン切り替えの間は INVALID_ENTITY のまま。
		//======================================================================================
		Core::GUID mainCameraGUID = {};		// シーン開始時に映すカメラ(シーンと一緒に保存する)
		Engine::ECS::Entity mainCamera = Engine::ECS::Limits::INVALID_ENTITY;

		/// <summary>メインカメラが居るかどうか</summary>
		bool HasMainCamera() const
		{
			return mainCamera != Engine::ECS::Limits::INVALID_ENTITY;
		}

		/// <summary>全部を無効に戻す</summary>
		void Clear()
		{
			mainCamera = Engine::ECS::Limits::INVALID_ENTITY;
		}
	};
}

template<>
struct Engine::ECS::ResourceTraits<App::WorldResource::SingletonEntityResource>
{
	static void Archive(Engine::Persistence::Archive& a_ar, void* a_pData)
	{
		auto& _res = Engine::EditorField::RefValue<App::WorldResource::SingletonEntityResource>(a_pData);
		a_ar.GUIDField("mainCameraGUID", _res.mainCameraGUID);
	}

	static void Edit(Engine::ECS::ResourceEditContext& a_context)
	{
		auto& _res = Engine::EditorField::RefValue<App::WorldResource::SingletonEntityResource>(a_context.pData);

		// 選び直したら、開き直さなくてもそのカメラで映す
		const Core::GUID _prevGUID = _res.mainCameraGUID;
		App::Editor::CompEditHelper::SelectEntityGUID(*a_context.pWorld, "Main Camera", _res.mainCameraGUID);
		if (_res.mainCameraGUID != _prevGUID)
		{
			_res.mainCamera = a_context.pWorld->GetEntity(_res.mainCameraGUID);
		}
	}
};


