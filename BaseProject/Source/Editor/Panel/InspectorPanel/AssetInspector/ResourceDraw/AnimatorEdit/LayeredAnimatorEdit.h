#pragma once

#include "Editor/Internal/EditorContext.h"
#include "Editor/EditorCommon.h"

namespace Engine::Graphics::Animation { class Animator; }

namespace Editor::Inspector
{
	/// <summary>
	/// レイヤーを持つアニメーター(.ojanim)の編集
	/// </summary>
	/// <remarks>
	/// 上から、保存・参照モデル、パラメーター、レイヤーの一覧と選んだレイヤーの設定、
	/// 選んだレイヤーのグラフ(ImNodes)の順に並べる。矢印はダブルクリックで条件の編集を開く。
	/// ノードエディターのコンテキストはアセットとレイヤーごとにここで持つ(アセットは ImGui / ImNodes を知らない)。
	/// 構成(レイヤー・ノード・パラメーター)を変えたら設計図の版数が上がり、再生中のインスタンスは作り直される
	/// </remarks>
	/// <param name="a_editContext">エディターコンテキスト</param>
	/// <param name="a_pAnimator">編集対象のアニメーター</param>
	/// <param name="a_handle">編集対象のハンドル</param>
	void LayeredAnimatorEdit(
		EditorContext& a_editContext,
		Graphics::Animation::Animator* a_pAnimator,
		const Handle<Graphics::Animation::Animator>& a_handle
	);
}
