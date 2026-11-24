#pragma once
#include "Editor/EditorCommon.h"

namespace Editor
{
	class IPanel;

	/// <summary>
	/// パネルを並べる土台(画面いっぱいのドック)
	///
	/// 土台の窓はメニューバーを持つので、メニューは BeginHost と EndHost の間に描く。
	///
	/// 配置は imgui.ini に残るので、ふだんは前回の並びのまま開く。
	/// 土台がまだ無いとき(初めて起動したとき)と Reset Layout のときだけ、
	/// 各パネルの GetDefaultDock を見て既定の配置を組む。
	/// (既定の配置が無いと、ini を消したときパネルが全部重なって浮いた状態で出る)
	/// </summary>
	class DockLayout
	{
	public:

		/// <summary>土台の窓を開く(画面いっぱい・動かせない)</summary>
		void BeginHost();

		/// <summary>ドックの場所を作る。初回と Reset のときは既定の配置を組んでから作る</summary>
		void DockSpace(const std::vector<std::unique_ptr<IPanel>>& a_panelVec);

		/// <summary>土台の窓を閉じる</summary>
		void EndHost();

		/// <summary>次のフレームで既定の配置へ戻す</summary>
		void RequestReset() { m_isResetRequested = true; }

	private:

		// 既定の配置を組む
		void BuildDefaultLayout(ImGuiID a_dockSpaceID, const std::vector<std::unique_ptr<IPanel>>& a_panelVec);

	private:

		bool m_isResetRequested = false;
	};
}
