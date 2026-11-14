#pragma once

#include "Engine/ECS/World/World.h"
#include "Engine/Resource/Data/Prefab/Prefab.h"

//==========================================================================================
// プレハブの中身(ルートが持つコンポーネントの値)を引く小物
//
// アイテムの性能(BuildStats)を、武器のプレハブを出さずに中身から読むのに使う。
// アイテムの .cpp だけが include する
//==========================================================================================
namespace App::Object::Garage
{
	/// <summary>
	/// プレハブのルートが持つコンポーネントの中身を引く
	/// </summary>
	/// <typeparam name="T">引くコンポーネントの型</typeparam>
	/// <param name="a_world">コンポーネントの型番号を引くワールド</param>
	/// <param name="a_prefab">読むプレハブ</param>
	/// <returns>持っていなければ nullptr</returns>
	template<typename T>
	const T* FindPrefabData(Engine::ECS::World& a_world, const Engine::Resource::Prefab& a_prefab)
	{
		const Engine::ECS::ComponentTypeID _typeID = a_world.GetCompTypeID<T>();
		if (_typeID == Engine::ECS::Limits::INVALID_COMPONENTTYPEID) return nullptr;

		const auto& _dataMap = a_prefab.GetDataMap();
		const auto _it = _dataMap.find(_typeID);
		if (_it == _dataMap.end() || _it->second.size() < sizeof(T)) return nullptr;
		return reinterpret_cast<const T*>(_it->second.data());
	}

	/// <summary>
	/// プレハブのルートがコンポーネントを持つか
	/// </summary>
	/// <typeparam name="T">確かめるコンポーネントの型</typeparam>
	/// <param name="a_world">コンポーネントの型番号を引くワールド</param>
	/// <param name="a_prefab">読むプレハブ</param>
	/// <returns>持っていれば true</returns>
	template<typename T>
	bool HasPrefabData(Engine::ECS::World& a_world, const Engine::Resource::Prefab& a_prefab)
	{
		return a_prefab.Has(a_world.GetCompTypeID<T>());
	}

	/// <summary>
	/// 数値を書式どおりの文字にする
	/// </summary>
	/// <param name="a_format">printf の書式(値は1つ)</param>
	/// <param name="a_value">値</param>
	/// <returns>文字</returns>
	inline std::string FormatStat(const char* a_format, float a_value)
	{
		char _buf[64] = {};
		std::snprintf(_buf, sizeof(_buf), a_format, a_value);
		return _buf;
	}
}
