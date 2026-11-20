#pragma once

#include "Engine/GameObject/BaseObject/BaseObject.h"

//==========================================================================================
// ガレージの UI への流し込み
//
// ガレージの UI はシーンへ置いた UIButton / UIElement を GUID で引き、
// 中身(画像・文字・濃さ・棒の長さ)だけを、名前で指した飾りへ入れる。
// 箱(AttachmentPoint)・一覧(AttachmentList)・性能の板(PerformanceView)のどれからも使うので、ここへまとめてある。
// 指した UI や飾りが無ければ何もしない(シーン側で飾りを消しても落ちないように)
//==========================================================================================
namespace App::Object::Garage
{
	/// <summary>
	/// 画像の飾りへテクスチャを入れる。絵が無ければ飾りごと隠す(白い板が出ないように)
	/// </summary>
	/// <param name="a_context">オブジェクトの文脈(UI とリソースを引く)</param>
	/// <param name="a_uiGUID">入れる先の UI</param>
	/// <param name="a_decoName">飾りの名前</param>
	/// <param name="a_texGUID">入れるテクスチャ。無効なら飾りを隠す</param>
	void SetDecorationImage(Engine::GameObject::ObjectContext& a_context, const Core::GUID& a_uiGUID, const char* a_decoName, const Core::GUID& a_texGUID);

	/// <summary>
	/// 文字の飾りへ文字を入れる
	/// </summary>
	/// <param name="a_context">オブジェクトの文脈(UI を引く)</param>
	/// <param name="a_uiGUID">入れる先の UI</param>
	/// <param name="a_decoName">飾りの名前</param>
	/// <param name="a_text">入れる文字</param>
	void SetDecorationText(Engine::GameObject::ObjectContext& a_context, const Core::GUID& a_uiGUID, const char* a_decoName, const std::string& a_text);

	/// <summary>
	/// 飾りの濃さ(色の α)を変える
	/// </summary>
	/// <param name="a_context">オブジェクトの文脈(UI を引く)</param>
	/// <param name="a_uiGUID">変える先の UI</param>
	/// <param name="a_decoName">飾りの名前</param>
	/// <param name="a_alpha">濃さ(0〜1)</param>
	void SetDecorationAlpha(Engine::GameObject::ObjectContext& a_context, const Core::GUID& a_uiGUID, const char* a_decoName, float a_alpha);

	/// <summary>
	/// 飾りの濃さ(色のアルファ)を読む
	/// </summary>
	/// <param name="a_context">オブジェクトの文脈</param>
	/// <param name="a_uiGUID">UI の GUID</param>
	/// <param name="a_decoName">飾りの名前</param>
	/// <param name="a_default">UI や飾りが無いときに返す値</param>
	/// <returns>濃さ</returns>
	float GetDecorationAlpha(Engine::GameObject::ObjectContext& a_context, const Core::GUID& a_uiGUID, const char* a_decoName, float a_default);

	/// <summary>
	/// 飾りを出す / 隠す
	/// </summary>
	/// <param name="a_context">オブジェクトの文脈(UI を引く)</param>
	/// <param name="a_uiGUID">変える先の UI</param>
	/// <param name="a_decoName">飾りの名前</param>
	/// <param name="a_isVisible">出すなら true</param>
	void SetDecorationVisible(Engine::GameObject::ObjectContext& a_context, const Core::GUID& a_uiGUID, const char* a_decoName, bool a_isVisible);

	/// <summary>
	/// 棒の飾りを、枠の飾りの幅に対する割合の長さにする。左端は枠に揃える
	/// </summary>
	/// <param name="a_context">オブジェクトの文脈(UI を引く)</param>
	/// <param name="a_uiGUID">変える先の UI</param>
	/// <param name="a_barName">棒の飾りの名前</param>
	/// <param name="a_bgName">枠の飾りの名前(この幅が満タン)</param>
	/// <param name="a_ratio">長さの割合(0〜1)</param>
	void SetDecorationBar(Engine::GameObject::ObjectContext& a_context, const Core::GUID& a_uiGUID, const std::string& a_barName, const std::string& a_bgName, float a_ratio);
}
