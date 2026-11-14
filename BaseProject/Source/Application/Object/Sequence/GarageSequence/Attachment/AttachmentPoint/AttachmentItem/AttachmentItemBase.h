#pragma once

#include "Engine/GameObject/BaseObject/BaseObject.h"

namespace App::Object::Garage
{
	/// <summary>
	/// アタッチメントの性能(性能の板に出す)。プレハブの中身から引く
	/// </summary>
	struct AttachmentStats
	{
		static constexpr size_t ROW_COUNT = 5;	// 出す項目の数

		bool isValid = false;
		std::string mode = "";					// 撃ち方("FULL AUTO" など)

		// 項目ごとの値(棒の長さの元)と、出す文字。並びはアイテムの種類ごと(GetStatLabel)
		std::array<float, ROW_COUNT> valueArray = {};
		std::array<std::string, ROW_COUNT> textArray = {};
	};

	// 上限の無い値(熱も弾倉も無い)。棒は満タンにする
	inline constexpr float STAT_NO_LIMIT = -1.0f;

	/// <summary>
	/// アタッチメントの保存される中身(シーンで設定する)
	/// </summary>
	struct AttachmentEntry
	{
		Core::GUID prefabGUID = {};		// 武器のプレハブ
		std::string name = "Weapon";	// 出す名前
		Core::GUID iconGUID = {};		// 一覧と箱に出す絵(斜めから撮った武器のスクリーンショット)
		std::string description = "";	// 説明(性能の板に出す)
	};

	//======================================================================================
	// 選べるアタッチメント
	//
	// アタッチメントのプレハブ、性能表、説明を持つ。持ち主は AttachmentPoint(unique_ptr)。
	// シーンのオブジェクトではない(置き場所も毎フレームの処理も持たない、一覧のデータ)。
	// 手と肩で性能の引き方・項目名が違うので、そこを派生(HandWeaponItem / ShoulderWeaponItem)が決める
	//======================================================================================
	class AttachmentItemBase
	{
	public:

		virtual ~AttachmentItemBase() = default;

		/// <summary>
		/// プレハブを読み、性能を引く。種類の違うプレハブなら性能は無効のまま
		/// </summary>
		/// <param name="a_context">オブジェクトの文脈(ワールドとリソースを引く)</param>
		void Load(Engine::GameObject::ObjectContext& a_context);

		/// <summary>
		/// 保存される中身を読み書きする
		/// </summary>
		/// <param name="a_ar">アーカイブ</param>
		void Archive(Engine::Persistence::Archive& a_ar);

		/// <summary>
		/// 保存される中身を編集する
		/// </summary>
		/// <param name="a_context">オブジェクトの文脈(アセットの選択に使う)</param>
		/// <returns>中身が変わったら true</returns>
		bool DrawInspector(Engine::GameObject::ObjectContext& a_context);

		//-------------------------------------------------------------------
		// 中身
		//-------------------------------------------------------------------

		/// <summary>
		/// 保存される中身を引く
		/// </summary>
		/// <returns>中身</returns>
		const AttachmentEntry& GetEntry() const { return m_entry; }

		/// <summary>
		/// 保存される中身を入れ替える(種類を変えて作り直すとき)。性能は Load で引き直す
		/// </summary>
		/// <param name="a_entry">中身</param>
		void SetEntry(const AttachmentEntry& a_entry) { m_entry = a_entry; }

		/// <summary>
		/// プレハブから引いた性能を引く
		/// </summary>
		/// <returns>性能。引けていなければ isValid が false</returns>
		const AttachmentStats& GetStats() const { return m_stats; }

		//-------------------------------------------------------------------
		// 種類ごとの決まり
		//-------------------------------------------------------------------

		/// <summary>
		/// 性能の項目名
		/// </summary>
		/// <param name="a_row">項目の番号(0〜ROW_COUNT-1)</param>
		/// <returns>項目名。範囲外なら空</returns>
		virtual const char* GetStatLabel(size_t a_row) const = 0;

		/// <summary>
		/// 値が小さいほどよい項目か(棒は一番小さい値を満タンにする)
		/// </summary>
		/// <param name="a_row">項目の番号</param>
		/// <returns>小さいほどよいなら true</returns>
		virtual bool IsLowerBetterStat(size_t /*a_row*/) const { return false; }

	protected:

		/// <summary>
		/// プレハブがこの種類の武器か
		/// </summary>
		/// <param name="a_world">コンポーネントの型番号を引くワールド</param>
		/// <param name="a_prefab">読んだプレハブ</param>
		/// <returns>この種類なら true</returns>
		virtual bool IsMatchPrefab(Engine::ECS::World& a_world, const Engine::Resource::Prefab& a_prefab) const = 0;

		/// <summary>
		/// プレハブの中身から性能を引く
		/// </summary>
		/// <param name="a_context">オブジェクトの文脈(ワールドとリソースを引く)</param>
		/// <param name="a_prefab">読んだプレハブ</param>
		/// <returns>性能</returns>
		virtual AttachmentStats BuildStats(Engine::GameObject::ObjectContext& a_context, const Engine::Resource::Prefab& a_prefab) const = 0;

		/// <summary>
		/// 種類の名前(知らせる文に出す)
		/// </summary>
		/// <returns>種類の名前</returns>
		virtual const char* GetKindName() const = 0;

	private:

		// 保存される中身
		AttachmentEntry m_entry = {};

		//-------------------------------------------------------------------
		// 実行中(保存しない)
		//-------------------------------------------------------------------
		Engine::Handle<Engine::Resource::Prefab> m_prefabHandle = {};	// 読んだプレハブ(付け替えで出すときにも使われる)
		AttachmentStats m_stats = {};									// プレハブから抜き出したアタッチメントの性能
	};
}
