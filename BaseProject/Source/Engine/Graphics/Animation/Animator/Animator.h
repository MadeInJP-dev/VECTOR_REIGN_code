#pragma once

#include "AnimatorParam.h"
#include "AnimatorLayer/AnimatorLayer.h"
#include "PoseModifier/PoseModifier.h"

namespace Engine::Resource
{
	class Model;
	class ResourceManager;
}

namespace Engine::Graphics::Animation
{
	class AnimatorInstance;

	/// <summary>
	/// アセットとして保存されるアニメータークラス(設計図)
	///
	/// レイヤーの並び・全レイヤーで共通のパラメーター・参照するモデルを持つ。
	/// 特定のモデルに依存するため、モデルのノード名やボーンレイヤーが変わる場合にはこちらも直す必要あり。
	///
	/// ・このクラスはアセットとして記憶されるものなので、このクラスからインスタンスを作り、エンティティ側はそちらを操作する
	/// ・実行中は読み取り専用。書き換えるのはエディターだけ
	/// ・構成(レイヤー・ノード・矢印・パラメーター)を変えたら RebuildReferences を呼ぶ。
	///   版数が上がるので、インスタンス側はそれを見て作り直す
	/// </summary>
	class Animator
	{
	public:

		// 保存の形の版。中身の並びを変えたら上げる(旧 StateGraph 形式は版を持たないので 0 として扱う)
		// 2 : 入力の定義を足し、ポーズ処理が入力を名前で指すようにした
		static constexpr uint32_t FORMAT_VERSION = 2;

		Animator() = default;
		~Animator() = default;
		NON_COPYABLE_MOVABLE(Animator);

		//--------------------------------------------------------------------------------------------
		// 保存・参照の解決
		//--------------------------------------------------------------------------------------------

		/// <summary>
		/// 保存・読み込み。読み込みでは番号の参照まで作り直す(アニメーションのハンドルは ResolveReferences)
		/// </summary>
		/// <param name="a_ar">保存先・読み込み元</param>
		void Archive(Persistence::Archive& a_ar);

		/// <summary>
		/// モデルを読み、各レイヤーのアニメーションのハンドルを引く
		/// </summary>
		/// <remarks>モデルは LoadImmediate で読むので、メインスレッドから呼ぶ</remarks>
		/// <param name="a_resourceManager">リソースの持ち主</param>
		void ResolveReferences(Resource::ResourceManager& a_resourceManager);

		/// <summary>アニメーションのハンドルから保存する番号を書き戻す(書き出しの前に呼ぶ)</summary>
		/// <param name="a_resourceManager">リソースの持ち主</param>
		void SyncAnimationIDs(const Resource::ResourceManager& a_resourceManager);

		/// <summary>中身を空にする</summary>
		void Release();

		/// <summary>
		/// 番号の参照(条件 → パラメーター)を作り直し、構成の版数を上げる
		/// </summary>
		/// <remarks>エディターでレイヤー・ノード・矢印・条件・パラメーターを変えた後に呼ぶ</remarks>
		void RebuildReferences();

		/// <summary>
		/// 条件が指すパラメーターの番号だけを作り直す。版数は上げない
		/// </summary>
		/// <remarks>条件のパラメーターを選び直しただけのときに呼ぶ(インスタンスを作り直さずに済む)</remarks>
		void ResolveParamIndices();

		/// <summary>
		/// ポーズ処理が指す入力の番号だけを作り直す。版数は上げない
		/// </summary>
		/// <remarks>ポーズ処理の入力を選び直しただけのときに呼ぶ</remarks>
		void ResolveInputIndices();

		//--------------------------------------------------------------------------------------------
		// レイヤー(エディター)
		//--------------------------------------------------------------------------------------------

		/// <summary>レイヤーを末尾(いちばん上。最後に掛かる)に足す</summary>
		/// <param name="a_name">レイヤーの名前</param>
		/// <returns>足したレイヤー</returns>
		AnimatorLayer& AddLayer(const std::string& a_name);

		/// <summary>レイヤーを消す</summary>
		/// <param name="a_index">レイヤーの番号</param>
		void RemoveLayer(size_t a_index);

		/// <summary>レイヤーの並び(掛かる順)を変える</summary>
		/// <param name="a_fromIndex">動かすレイヤーの番号</param>
		/// <param name="a_toIndex">動かした後の番号</param>
		void MoveLayer(size_t a_fromIndex, size_t a_toIndex);

		/// <summary>レイヤーの数を返す</summary>
		size_t GetLayerCount() const { return m_upLayers.size(); }

		/// <summary>番号からレイヤーを引く</summary>
		/// <param name="a_index">レイヤーの番号(0 がいちばん下)</param>
		/// <returns>レイヤー。範囲外なら nullptr</returns>
		const AnimatorLayer* GetLayer(size_t a_index) const;

		/// <summary>番号からレイヤーを引く(エディターで書き換える)</summary>
		/// <param name="a_index">レイヤーの番号(0 がいちばん下)</param>
		/// <returns>レイヤー。範囲外なら nullptr</returns>
		AnimatorLayer* RefLayer(size_t a_index);

		/// <summary>名前からレイヤーの番号を引く</summary>
		/// <param name="a_name">レイヤーの名前</param>
		/// <returns>番号。無ければ ANIMATOR_INVALID_INDEX</returns>
		uint32_t FindLayerIndex(std::string_view a_name) const;

		//--------------------------------------------------------------------------------------------
		// パラメーター(エディター)
		//--------------------------------------------------------------------------------------------

		/// <summary>パラメーターを足す。名前が重なるときは後ろに番号を付ける</summary>
		/// <param name="a_name">パラメーター名</param>
		/// <param name="a_type">型</param>
		/// <returns>足したパラメーター。次にパラメーターを足すか消すまで有効</returns>
		AnimatorParam& AddParam(const std::string& a_name, EParamType a_type);

		/// <summary>パラメーターを消す。これを使っている条件・レイヤーの重み・トリガーも外す</summary>
		/// <param name="a_hash">パラメーター名のハッシュ</param>
		void RemoveParam(UINT a_hash);

		/// <summary>パラメーターの名前を変え、これを指す条件・重み・トリガーを付け替える</summary>
		/// <param name="a_hash">今の名前のハッシュ</param>
		/// <param name="a_name">新しい名前</param>
		/// <returns>変えられたら true。無いか、ほかと名前が重なるときは false</returns>
		bool RenameParam(UINT a_hash, const std::string& a_name);

		/// <summary>
		/// パラメーターを引く(エディターで型や既定値を変える)
		/// </summary>
		/// <remarks>名前はハッシュとずれるので、ここからは変えずに RenameParam で変える</remarks>
		/// <param name="a_hash">パラメーター名のハッシュ</param>
		/// <returns>パラメーター。無ければ nullptr</returns>
		AnimatorParam* RefParam(UINT a_hash);

		/// <summary>パラメーターの定義の一覧を返す</summary>
		const std::vector<AnimatorParam>& GetParams() const { return m_params; }

		//--------------------------------------------------------------------------------------------
		// 入力(エディター)
		//
		// ポーズ処理に渡す連続値の枠。並びの番号が値の枠の番号になる(ANIMATOR_MAX_INPUTS 個まで)。
		// 何を書くかは書く側(ECS)が名前で決める
		//--------------------------------------------------------------------------------------------

		/// <summary>入力を足す。名前が重なるときは後ろに番号を付ける。枠がいっぱいなら足さない</summary>
		/// <param name="a_name">入力名</param>
		/// <param name="a_type">型</param>
		/// <returns>足したら true</returns>
		bool AddInput(const std::string& a_name, EAnimatorInputType a_type);

		/// <summary>入力を消す。これを指すポーズ処理の参照も外す</summary>
		/// <param name="a_hash">入力名のハッシュ</param>
		void RemoveInput(UINT a_hash);

		/// <summary>入力の名前を変え、これを指すポーズ処理の参照を付け替える</summary>
		/// <param name="a_hash">今の名前のハッシュ</param>
		/// <param name="a_name">新しい名前</param>
		/// <returns>変えられたら true。無いか、ほかと名前が重なるときは false</returns>
		bool RenameInput(UINT a_hash, const std::string& a_name);

		/// <summary>入力の型を変える(参照の番号を作り直し、版数を上げる)</summary>
		/// <param name="a_hash">入力名のハッシュ</param>
		/// <param name="a_type">新しい型</param>
		void SetInputType(UINT a_hash, EAnimatorInputType a_type);

		/// <summary>入力の定義の一覧を返す</summary>
		const std::vector<AnimatorInputDef>& GetInputs() const { return m_inputs; }

		/// <summary>名前のハッシュから入力の番号(値の枠の番号)を引く</summary>
		/// <param name="a_hash">入力名のハッシュ</param>
		/// <returns>番号。無ければ ANIMATOR_INVALID_INDEX</returns>
		uint32_t FindInputIndex(UINT a_hash) const { return Animation::FindInputIndex(m_inputs, a_hash); }

		//--------------------------------------------------------------------------------------------
		// ポーズ処理の列(エディター)
		//--------------------------------------------------------------------------------------------

		/// <summary>ポーズ処理の列を返す(レイヤーの合成の後に、並び順に掛ける)</summary>
		const std::vector<PoseModifier>& GetPoseModifiers() const { return m_poseModifiers; }

		/// <summary>
		/// ポーズ処理の列を返す(エディターで書き換える)
		/// </summary>
		/// <remarks>
		/// 足す・消す・並べ替える・種類を変えたら RebuildReferences を、
		/// ノード名を変えたら ResolvePoseModifierNodes を呼ぶ
		/// </remarks>
		std::vector<PoseModifier>& RefPoseModifiers() { return m_poseModifiers; }

		/// <summary>ポーズ処理のノード名を、参照モデルのノード番号へ直す(モデルが無ければ何もしない)</summary>
		/// <param name="a_resourceManager">モデルを引く先</param>
		void ResolvePoseModifierNodes(const Resource::ResourceManager& a_resourceManager);

		//--------------------------------------------------------------------------------------------
		// 実行(インスタンスから呼ぶ)
		//--------------------------------------------------------------------------------------------

		/// <summary>値の箱を、パラメーターの既定値で埋め直す</summary>
		/// <param name="a_rParamSet">埋める値の箱</param>
		void InitParamSet(ParamSet& a_rParamSet) const;

		/// <summary>
		/// レイヤーのステート遷移を1回評価する
		/// </summary>
		/// <param name="a_layerIndex">レイヤーの番号。グラフを持たない種類なら遷移しない</param>
		/// <param name="a_currentIndex">今のステートの番号</param>
		/// <param name="a_rParamSet">パラメーターの値(使った Trigger は false に戻る)</param>
		/// <param name="a_normalizedTime">今のステートに入ってからの再生量をクリップの長さで割った値(終了時間の判定に使う)</param>
		/// <param name="a_pOutBlendDuration">渡すと、遷移したときに矢印のブレンド時間(秒)を書く</param>
		/// <returns>次のステートの番号。遷移しなければ a_currentIndex</returns>
		uint32_t EvaluateTransition(size_t a_layerIndex, uint32_t a_currentIndex, ParamSet& a_rParamSet, float a_normalizedTime, float* a_pOutBlendDuration = nullptr) const;

		//--------------------------------------------------------------------------------------------
		// 名前・モデル
		//--------------------------------------------------------------------------------------------

		/// <summary>アニメーターの名前を返す</summary>
		const std::string& GetName() const { return m_name; }

		/// <summary>アニメーターの名前を変える</summary>
		/// <param name="a_name">新しい名前</param>
		void SetName(const std::string& a_name) { m_name = a_name; }

		/// <summary>参照するモデルの GUID を返す</summary>
		const Core::GUID& GetModelGUID() const { return m_modelGUID; }

		/// <summary>参照するモデルを変える。変えたら ResolveReferences を呼び直す</summary>
		/// <param name="a_guid">モデルの GUID</param>
		void SetModelGUID(const Core::GUID& a_guid) { m_modelGUID = a_guid; }

		/// <summary>参照するモデルの GUID を返す(エディターで書き換える。変えたら ResolveReferences を呼び直す)</summary>
		Core::GUID& RefModelGUID() { return m_modelGUID; }

		/// <summary>参照するモデルのハンドルを返す(エディターで書き換える)</summary>
		Handle<Resource::Model>& RefModelHandle() { return m_modelHandle; }

		/// <summary>参照するモデルのハンドル(ResolveReferences で引く)</summary>
		const Handle<Resource::Model>& GetModelHandle() const { return m_modelHandle; }

		//--------------------------------------------------------------------------------------------
		// 版数
		//--------------------------------------------------------------------------------------------

		/// <summary>構成の版数。RebuildReferences のたびに、全アニメーターで重ならない新しい値になる。インスタンスはこれが変わったら作り直す</summary>
		uint32_t GetStructureVersion() const { return m_structureVersion; }

		/// <summary>読み込んだ回数。エディターが読み直されたかを見て、ノードの位置を反映し直すのに使う</summary>
		uint32_t GetLoadCount() const { return m_loadCount; }

	private:

		/// <summary>
		/// パラメーターの一覧の中で重ならない名前を作る
		/// </summary>
		/// <param name="a_name">付けたい名前</param>
		/// <returns>重ならなければ a_name、重なれば後ろに番号を付けた名前</returns>
		std::string MakeUniqueParamName(const std::string& a_name) const;

		/// <summary>
		/// 入力の一覧の中で重ならない名前を作る
		/// </summary>
		/// <param name="a_name">付けたい名前</param>
		/// <returns>重ならなければ a_name、重なれば後ろに番号を付けた名前</returns>
		std::string MakeUniqueInputName(const std::string& a_name) const;

	private:

		//-------------------------------------------
		// 識別・参照
		//-------------------------------------------

		// アニメーター自身の名前
		std::string m_name;

		// 参照モデル
		Core::GUID m_modelGUID = {};
		Handle<Resource::Model> m_modelHandle = {};

		//-------------------------------------------
		// 中身
		//-------------------------------------------

		// 初めの項目から順に掛かっていく : 後ろに行くほど最終結果になる
		std::vector<std::unique_ptr<AnimatorLayer>> m_upLayers = {};

		// パラメーター : 全レイヤーで共通
		std::vector<AnimatorParam> m_params = {};

		// 入力 : ポーズ処理に渡す連続値の枠の定義
		std::vector<AnimatorInputDef> m_inputs = {};

		// ポーズ処理 : レイヤーの合成の後に、並び順に掛ける
		std::vector<PoseModifier> m_poseModifiers = {};

		//-------------------------------------------
		// 版数
		//-------------------------------------------

		uint32_t m_structureVersion = 0;
		uint32_t m_loadCount = 0;
	};
}
