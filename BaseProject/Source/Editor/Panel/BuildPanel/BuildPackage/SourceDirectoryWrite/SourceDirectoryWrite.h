#pragma once

#include "Editor/EditorCommon.h"

namespace Editor::Build
{
	struct BuildContext;
	class BuildPlan;

	/// <summary>
	/// "ソース" フォルダ : 受け取った側がビルドできる一式
	///
	/// &lt;名前&gt;/ソース/   Source/・ソリューションとプロジェクト・.editorconfig・Resource/・シェーダーのソース
	/// &lt;名前&gt;/Library/ ライブラリ(vcxproj は ..\Library を見る)
	///
	/// 書き出す予定を BuildPlan に積むだけ。実際に写すのは BuildPlan::Execute
	/// </summary>
	class SourceDirectoryWrite
	{
	public:

		/// <summary>ソースフォルダ(とライブラリ)の書き出しを積む</summary>
		bool Build(const BuildContext& a_context, BuildPlan& a_plan);

	private:

		// Source 以下と、プロジェクトのファイル
		bool CopySource(const BuildContext& a_context, BuildPlan& a_plan);

		// ライブラリ
		bool CopyLibrary(const BuildContext& a_context, BuildPlan& a_plan);

		// シェーダーのソース : vcxproj が FxCompile で持っているので Asset/Shader/ に .hlsl / .hlsli を置く
		bool CopyShader(const BuildContext& a_context, BuildPlan& a_plan);
	};
}
