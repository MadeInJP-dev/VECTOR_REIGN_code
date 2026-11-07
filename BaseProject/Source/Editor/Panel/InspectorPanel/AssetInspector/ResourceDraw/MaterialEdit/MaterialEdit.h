#pragma once

#include "../../../../../Internal/EditorContext.h"
#include "Editor/EditorCommon.h"

namespace Editor::Inspector
{
	/// <summary>
	/// マテリアルの編集・詳細表示(マテリアルのアセット。Save でマテリアルのファイルへ書く)
	/// </summary>
	/// <param name="a_editContext">エディターコンテキスト</param>
	/// <param name="a_pMaterial">編集対象のマテリアル</param>
	void MaterialEdit(EditorContext& a_editContext, Resource::Material* a_pMaterial);

	/// <summary>
	/// マテリアルの値・テクスチャの入力欄だけを出す(保存はしない。モデルの中のマテリアルの編集にも使う)
	/// 変えたら描画用の値をその場で作り直す
	/// </summary>
	/// <param name="a_editContext">エディターコンテキスト</param>
	/// <param name="a_material">編集対象のマテリアル</param>
	/// <param name="a_canRename">名前を変えられるか(モデルの中のものは、名前が枠の番号の元なので変えさせない)</param>
	/// <returns>何か変えたら true</returns>
	bool MaterialFields(EditorContext& a_editContext, Resource::Material& a_material, bool a_canRename);
}
