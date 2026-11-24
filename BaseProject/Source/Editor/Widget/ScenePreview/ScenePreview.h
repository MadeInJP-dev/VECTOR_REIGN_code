#pragma once

#include "Editor/EditorCommon.h"
#include "Engine/Resource/Common/LoadScope.h"

namespace Engine
{
	namespace ECS { class World; }
	namespace Graphics::Pipeline { class RenderingPipelineAsset; }
}

namespace Editor
{
	class EditorCamera;

	/// <summary>
	/// 確認用の画面が持つ「小さなシーン」
	///
	/// エフェクトエディターとプレハブエディターは、どちらも
	///   ・ゲームと同じ構成の専用ワールドを1つ持ち、開いている間はゲームのシーンの代わりに回す
	///   ・描画構成は開いた瞬間にゲームが使っていたものを借りる(絵作りを本番と揃えるため)
	///   ・カメラはシーンビューと同じ EditorCamera(右ドラッグ中だけ操作)
	///   ・再生(一時停止・速度)・目安の格子・出力をモーダルの中に画像で出す
	/// という同じ作りで、同じコードを二重に持っていた。その共通部分をここにまとめる。
	///
	/// 何を出すか(エフェクト / プレハブ)と編集欄は、持ち主の画面が受け持つ。
	/// </summary>
	class ScenePreview
	{
	public:

		// a_pServices : アプリ寿命のサービス一式(借り物)
		explicit ScenePreview(Engine::EngineServices* a_pServices);
		~ScenePreview();
		NON_COPYABLE_NON_MOVABLE(ScenePreview);

		//----------------------------------------------------------------------------------
		// 開閉
		//----------------------------------------------------------------------------------

		/// <summary>
		/// 開くときの用意 : ワールドとカメラを作り(初回だけ)、描画構成を借り、カメラを定位置へ戻す。
		/// 再生も頭から(止めていても動かす)
		/// </summary>
		void BeginOpen();

		/// <summary>閉じるとき : 押しっぱなし扱いを閉じたあとへ持ち越さない</summary>
		void EndOpen();

		/// <summary>終了処理。World::Release() は呼ばない(下の m_upWorld の説明)</summary>
		void Release();

		//----------------------------------------------------------------------------------
		// ワールド
		//----------------------------------------------------------------------------------

		/// <summary>確認用のワールド(BeginOpen の前は nullptr)</summary>
		Engine::ECS::World* RefWorld() const { return m_upWorld.get(); }

		/// <summary>
		/// ゲームのシーンと同じ順でフェーズを回す(BeginFrame から PostUpdate まで)。
		/// a_dt は止めている間 0、それ以外は速度を掛けたもの(GetDeltaTime)を渡す
		/// </summary>
		void RunUpdate(float a_dt);

		/// <summary>描画命令を積む : PreDraw〜PostDraw、このプレビューのカメラ、目安の格子</summary>
		void RunDraw();

		/// <summary>渡したものを片付ける(解放予約をこの場で消化する)</summary>
		void DestroyEntities(const std::vector<ECS::Entity>& a_entityVec);

		/// <summary>居るものを全部片付ける(出したものが動いて出したもの(弾・エフェクト)も含めて)</summary>
		void DestroyAllEntities();

		//----------------------------------------------------------------------------------
		// 再生
		//----------------------------------------------------------------------------------

		/// <summary>再生の状態を掛けた経過時間。止めている間は 0(その瞬間で固まる)</summary>
		float GetDeltaTime(float a_dt) const { return m_isPlaying ? (a_dt * m_playSpeed) : 0.0f; }

		bool IsPlaying() const { return m_isPlaying; }
		void SetPlaying(bool a_isPlaying) { m_isPlaying = a_isPlaying; }

		//----------------------------------------------------------------------------------
		// カメラ
		//----------------------------------------------------------------------------------

		/// <summary>フリーカメラの更新(MainEditor がシーンビューのカメラの代わりに呼ぶ)</summary>
		void UpdateCamera(float a_dt);

		/// <summary>カメラの割り込み行列</summary>
		bool TryGetCameraOverride(Math::Matrix& a_outWorldMat, Math::Matrix& a_outProjMat) const;

		/// <summary>カメラ(ギズモを出すのに使う)。BeginOpen の前は nullptr</summary>
		EditorCamera* RefCamera() const { return m_upCamera.get(); }

		//----------------------------------------------------------------------------------
		// UI の部品(上段に並べる順は持ち主が決める)
		//----------------------------------------------------------------------------------

		void DrawPlayButton();			// Play / Pause
		void DrawSpeedSlider();			// 再生速度
		void DrawGridToggle();			// 目安の格子
		void DrawResetCameraButton();	// カメラを定位置へ

		/// <summary>デバッグ線が切られているとき、格子などが出ない理由を添える</summary>
		void DrawWireOffNote(bool a_isNeeded) const;

		/// <summary>
		/// このプレビューの出力を、収まる大きさの画像で出す
		/// </summary>
		/// <param name="a_reserveLines">下に残す行数(情報欄のぶん)</param>
		/// <param name="a_outMin">画像の左上(スクリーン座標)。ギズモを重ねるのに使う</param>
		/// <param name="a_outSize">画像の大きさ</param>
		/// <returns>画像を出せたら true(描画構成や出力がまだ無ければ理由を出して false)</returns>
		bool DrawViewport(float a_reserveLines, ImVec2& a_outMin, ImVec2& a_outSize);

	private:

		// このプレビューのカメラを GraphicsEngine へ積む
		// (このワールドにはカメラのエンティティが居ないので、システム任せにできない)
		void SubmitCamera();

		// 目安になる格子をデバッグ線で描く(大きさの把握用。出す位置の原点に敷く)
		void DrawGrid() const;

		// カメラを定位置へ
		void ResetCamera();

	private:

		// アプリ寿命のサービス一式(借り物)
		Engine::EngineServices* m_pServices = nullptr;

		// 確認用のワールド。
		// 閉じても捨てずに使い回す(開くたびに組み立て直すと重い)。
		// 読んだリソースはこのプレビューの読み込みの場が持つ(下の m_loadScope)
		std::unique_ptr<Engine::ECS::World> m_upWorld = nullptr;

		// 読み込みの場 : このワールドで出したものが読んだリソースの持ち主(LoadScope.h)。
		// ワールドを作るときに作り、中身を全部消したら作り直す(それまでに読んだものを手放す)
		Engine::Resource::LoadScopeID m_loadScope = Engine::Resource::PERSISTENT_LOAD_SCOPE;

		// 読み込みの場を作り直す : 前の場は外し、新しい場を作る
		void ResetLoadScope();

		// シーンビューと同じフリーカメラ。
		// プレビュー専用の実体を持つ(シーンビュー側の位置を動かさないため)
		std::unique_ptr<EditorCamera> m_upCamera = nullptr;

		//----------------------------------------------------------------------------------
		// 描画構成
		//
		// 開いた時点でゲームが使っていたものを借りる。
		// カメラが一度も積まれていなければ無効のままで、プレビューは出ない
		//----------------------------------------------------------------------------------
		Engine::Handle<Engine::Graphics::Pipeline::RenderingPipelineAsset> m_pipelineHandle = {};

		// このプレビューのカメラを GraphicsEngine 側で識別する鍵。
		// ワールドが違えば別のカメラとして扱われるので、添字は固定でよい
		static constexpr uint32_t PREVIEW_CAMERA_ENTITY = 0;

		//----------------------------------------------------------------------------------
		// 再生・表示
		//----------------------------------------------------------------------------------
		bool  m_isPlaying = true;		// 時間を進めるか
		float m_playSpeed = 1.0f;		// 再生速度の倍率
		bool  m_isDrawGrid = true;		// 目安の格子を出すか
		float m_gridSize = 10.0f;		// 格子の半径(m)
	};
}
