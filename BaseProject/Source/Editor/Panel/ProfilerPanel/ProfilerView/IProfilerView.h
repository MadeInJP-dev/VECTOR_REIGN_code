#pragma once

#include "Editor/EditorCommon.h"
#include "Editor/Internal/EditorContext.h"

namespace Editor
{
	/// <summary>
	/// プロファイラパネルに並べる表示1つ分の基底
	///
	/// パネルは左の一覧に GetName を並べ、選ばれたものの Draw を右に描くだけ。
	/// 何をどう計って何を出すかは、それぞれの派生クラスが持つ。
	/// 表示を足すときは、これを継承して ProfilerPanel のコンストラクタで登録する
	///
	/// Draw は選ばれている間だけ呼ばれる。取り直しを頼む表示(ECS / Graphics)は、
	/// 見ていない間は計測の手間をかけない
	/// </summary>
	class IProfilerView
	{
	public:

		virtual ~IProfilerView() = default;

		/// <summary>左の一覧と見出しに出す名前</summary>
		virtual const char* GetName() const = 0;

		/// <summary>見出しの下に添える、この表示で何が分かるかの一言</summary>
		virtual const char* GetDescription() const = 0;

		/// <summary>中身を描く(ウィンドウと見出しはパネルが出す)</summary>
		virtual void Draw(EditorContext& a_editContext) = 0;
	};
}
