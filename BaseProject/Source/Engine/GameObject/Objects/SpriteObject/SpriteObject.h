#pragma once

#include "Engine/GameObject/BaseObject/BaseObject.h"

namespace Engine::GameObject
{
	//======================================================================================
	// 2D の置き場所 : 画面のどこに、どの向き・どの大きさで置くか
	//
	// 位置・回転・倍率・Z順は親から見た値(ローカル)。画面での値は SpriteObject::CalcWorldTransform で引く。
	// 行列は「倍率 → Z軸回り → 平行移動」だけでできているので、掛け合わせても必ずこの4つへ戻せる(倍率は縦横同じ)。
	// Z順は行列の Z の移動に入れる(倍率は掛からない)ので、親子では足し算になる。
	//
	// 回す向きは画面の座標(左上原点・下が +Y)で時計回り。描画(GraphicsEngine::PushUIData)と同じ向き
	//======================================================================================
	struct SpriteTransform
	{
		Math::Vector2 pixelPos = {};			// ピボットの座標(px)
		Math::Vector2 pixelSize = {};			// 自分の矩形の大きさ(px)。倍率を掛ける前の値
		float rotation = 0.0f;					// 回転(度)
		Math::Vector2 pivot = { 0.5f, 0.5f };	// 回転軸・基準点(正規化[0,1], 0.5=中心)。この点が pixelPos に来る
		float layer = 0.0f;						// Z順。大きいほど手前
		float scale = 1.0f;						// 等倍の倍率
		Math::Vector2 editSize = {};			// エディターでいじるときの大きさ(倍率を掛ける前)。保存しない

		//==================================================================================

		/// <summary>大きさを持っているか(幅0の矩形はどこにも当たらない)</summary>
		/// <returns>縦横とも 0 より大きければ true</returns>
		bool HasSize() const { return pixelSize.x > 0.0f && pixelSize.y > 0.0f; }

		/// <summary>
		/// 自分の上の点(ピボットからのずれ, px)を、置き場所の外の座標へ直す
		/// </summary>
		/// <param name="a_localOffset">ピボットからのずれ(px)。倍率と回転を掛ける前の値</param>
		/// <returns>外の座標(画面での置き場所なら画面の座標)</returns>
		Math::Vector2 ToScreenPos(const Math::Vector2& a_localOffset) const;

		/// <summary>
		/// 外の座標を、自分の上の点(ピボットからのずれ, px)へ戻す。ToScreenPos の逆
		/// </summary>
		/// <param name="a_screenPos">外の座標</param>
		/// <param name="a_outLocalOffset">ピボットからのずれ(px)</param>
		/// <returns>倍率が 0 で戻せないときは false(a_outLocalOffset は変えない)</returns>
		bool ToLocalPos(const Math::Vector2& a_screenPos, Math::Vector2& a_outLocalOffset) const;

		/// <summary>
		/// 位置・回転・倍率・Z順から行列を組む
		/// </summary>
		/// <returns>行ベクトル用の行列(点は 倍率 → 回転 → 移動 の順に掛かる)</returns>
		/// <remarks>点の移り先は ToScreenPos と同じ。Z は倍率を掛けずに移動だけ持たせる</remarks>
		Math::Matrix MakeMatrix() const;

		/// <summary>
		/// 行列から位置・回転・倍率・Z順を取り出す
		/// </summary>
		/// <param name="a_matrix">MakeMatrix で組んだもの(を掛け合わせたもの)</param>
		/// <returns>位置・回転・倍率・Z順だけを入れた置き場所(大きさ・ピボットは既定値)</returns>
		static SpriteTransform FromMatrix(const Math::Matrix& a_matrix);

		/// <summary>
		/// 度で回す
		/// </summary>
		/// <param name="a_value">回すベクトル</param>
		/// <param name="a_degree">角度(度)。画面の座標で時計回り</param>
		/// <returns>回したベクトル</returns>
		static Math::Vector2 RotateDeg(const Math::Vector2& a_value, float a_degree);

		/// <summary>
		/// 点が回転した矩形の内側にあるか
		/// </summary>
		/// <param name="a_point">判定する点(px)</param>
		/// <param name="a_pixelPos">ピボットの座標(px)</param>
		/// <param name="a_pixelSize">矩形の大きさ(px)</param>
		/// <param name="a_pivot">正規化ピボット[0,1]</param>
		/// <param name="a_rotationDeg">回転(度)</param>
		/// <param name="a_hitPadding">矩形へ足す余白(px)</param>
		/// <returns>内側(縁を含む)なら true。大きさが無ければ false</returns>
		/// <remarks>描画のクアッドと同じ式で軸を作るので、絵と判定がずれない</remarks>
		static bool IsPointInside(
			const Math::Vector2& a_point,
			const Math::Vector2& a_pixelPos,
			const Math::Vector2& a_pixelSize,
			const Math::Vector2& a_pivot,
			float a_rotationDeg,
			const Math::Vector2& a_hitPadding = {});
	};

	//======================================================================================
	// 2D 空間に置くオブジェクトの土台
	//
	// 置き場所(SpriteTransform)と、全体へ乗算で掛ける色を持つ。2D で描くオブジェクトはこれを継承する。
	//
	// ・親子(BaseObject の親)の下に置くと、親の行列(位置・回転・倍率・Z順)に追従する。
	//   置き場所の値は親から見たもの。画面での値は CalcWorldTransform で引く。
	//   親が置き場所を持たない(進行役など)なら、ローカルがそのまま画面での値になる。
	// ・実行中だけのずらし(SetRuntimeOffset)は保存せず、ローカル行列に入る(子も一緒にずれる)。
	// ・保存の形は派生ごとに決まっているので、自分では保存しない。
	//   派生が自分の区切りの中で ArchiveSprite を呼ぶ(キーの並びは ArchiveSprite を参照)
	//======================================================================================
	class SpriteObject : public BaseObject
	{
	public:

		// 継承されるうえに Cast の行き先にもなるので、型の連鎖に載せる
		ENGINE_TYPE_CHAIN_BASE(SpriteObject, BaseObject);

		SpriteObject() = default;

		/// <summary>
		/// 置き場所と色の編集欄を出す
		/// </summary>
		/// <remarks>欄の並びを自分で決めたい派生は、これを呼ばずに DrawSpriteInspector を好きな位置で呼ぶ</remarks>
		void DrawInspector(ObjectContext& a_context) override;

		/// <summary>
		/// シーンビュー上にピボットのハンドルを出し、ドラッグで画面での位置を動かす
		/// </summary>
		/// <returns>ハンドルを出したら true</returns>
		bool DrawGizmo(const ObjectGizmoContext& a_ctx, ObjectContext& a_context) override;

		//-----------------------------------------------------------------------
		// 置き場所
		//-----------------------------------------------------------------------

		/// <summary>置き場所(親から見た値。実行中だけのずらしは含まない)</summary>
		/// <returns>保存される値そのもの</returns>
		const SpriteTransform& GetTransform() const { return m_transform; }

		/// <summary>
		/// 画面での置き場所 : 置き場所に実行中だけのずらしと親の行列を掛けたもの
		/// </summary>
		/// <returns>画面での置き場所</returns>
		/// <remarks>
		/// 変わるのは位置・回転・倍率・Z順(layer は親の Z順との足し算)。大きさ(pixelSize)とピボットは自分の値のまま
		/// (大きさへ倍率を掛けるかは使う側の決まりに従う。親の倍率も scale に入っている)。
		/// 回転は行列から戻さず足し算で出すので、入れた値(370度など)が丸められない
		/// </remarks>
		SpriteTransform CalcWorldTransform() const;

		/// <summary>画面でのピボットの位置(px)</summary>
		/// <returns>CalcWorldTransform().pixelPos と同じ</returns>
		Math::Vector2 GetWorldPixelPos() const { return CalcWorldTransform().pixelPos; }

		/// <summary>
		/// 画面でのピボットの位置(px)を入れる
		/// </summary>
		/// <param name="a_screenPos">画面での位置(px)</param>
		/// <remarks>親の行列を戻して、親から見た値に直してから入れる(並べる側が画面の座標で決めるとき用)</remarks>
		void SetWorldPixelPos(const Math::Vector2& a_screenPos);

		/// <summary>
		/// 画面での左上と大きさ(px)で置く
		/// </summary>
		/// <param name="a_topLeft">矩形の左上(画面, px)</param>
		/// <param name="a_size">矩形の大きさ(px)</param>
		/// <remarks>ピボットが左上でなくても、矩形の左上が a_topLeft に来るようにずらす(回転は見ない)</remarks>
		void SetWorldPixelRect(const Math::Vector2& a_topLeft, const Math::Vector2& a_size);

		/// <summary>
		/// 実行中だけのずらし(px)を入れる
		/// </summary>
		/// <param name="a_offset">ずらす量(px, 親から見た値)</param>
		/// <remarks>
		/// 置き場所は変えずに一時的に動かすとき(横から滑り込むメニューなど)に使う。
		/// 置き場所の pixelPos を書き換えると、動いている途中でシーンを保存したときにずれたまま残るため、別に持って保存しない。
		/// ローカル行列に入るので、子も一緒にずれる(親1つへ入れれば足りる)
		/// </remarks>
		void SetRuntimeOffset(const Math::Vector2& a_offset) { m_runtimeOffset = a_offset; }

		//-----------------------------------------------------------------------
		// 色
		//-----------------------------------------------------------------------

		/// <summary>全体へ乗算で掛ける色</summary>
		/// <returns>保存される色</returns>
		const Math::Color& GetColor() const { return m_color; }

		/// <summary>全体へ乗算で掛ける色を入れる</summary>
		/// <param name="a_color">色(白で素のまま)</param>
		void SetColor(const Math::Color& a_color) { m_color = a_color; }

		//-----------------------------------------------------------------------
		// 行列(BaseObject) : 子はこの行列に追従する
		//-----------------------------------------------------------------------

		/// <inheritdoc/>
		/// <remarks>置き場所の位置(実行中だけのずらし込み)・回転・倍率・Z順から組み立てる</remarks>
		Math::Matrix CalcLocalMatrix() const override;

		/// <inheritdoc/>
		/// <remarks>画面での置き場所を古い親の中で求め、新しい親の中の値へ戻す。回転・倍率・Z順は差だけを足し引きする</remarks>
		void RebaseLocal(const Math::Matrix& a_oldParentWorld, const Math::Matrix& a_newParentWorld) override;

	protected:

		/// <summary>
		/// 色と置き場所を保存・読み込みする
		/// </summary>
		/// <param name="a_ar">派生が開いた区切りの中のアーカイブ</param>
		/// <remarks>
		/// キーは Color・PosPixel・SizePixel・m_rotation・m_pivot・m_layer・m_scale の順(区切りの中は並び順で読むので変えないこと)。
		/// 読み込み後は editSize を pixelSize に合わせる
		/// </remarks>
		void ArchiveSprite(Persistence::Archive& a_ar);

		/// <summary>
		/// 色と置き場所の編集欄を出す
		/// </summary>
		/// <param name="a_screenW">描画解像度の幅(px)。RefreshTransform で画面中央へ戻すのに使う</param>
		/// <param name="a_screenH">描画解像度の高さ(px)</param>
		void DrawSpriteInspector(float a_screenW, float a_screenH);

		/// <summary>
		/// 描画解像度を引く
		/// </summary>
		/// <param name="a_context">サービス群を運ぶコンテキスト</param>
		/// <param name="a_outW">幅(px)</param>
		/// <param name="a_outH">高さ(px)</param>
		/// <returns>引けないとき・0 のときは false</returns>
		static bool TryGetRenderSize(const ObjectContext& a_context, float& a_outW, float& a_outH);

	private:

		/// <summary>親のワールド行列(親が居なければ単位行列)</summary>
		/// <returns>親のワールド行列</returns>
		Math::Matrix CalcParentWorldMatrix() const;

	protected:

		// 置き場所(保存される)。位置・回転・倍率・Z順は親から見た値
		SpriteTransform m_transform = {};

		// 全体へ乗算で掛ける色(保存される)
		Math::Color m_color = Engine::Color::WHITE;

	private:

		// 実行中だけのずらし(px)。持ち主(滑り込むメニューなど)が入れる。保存しない
		Math::Vector2 m_runtimeOffset = {};
	};
}
