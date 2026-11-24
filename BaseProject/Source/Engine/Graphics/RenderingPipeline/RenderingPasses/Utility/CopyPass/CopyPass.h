#pragma once

#include "Engine/Graphics/RenderingPipeline/Core/Pass/Pass.h"

namespace Engine::Graphics::Pipeline
{
	/// <summary>
	/// 入力をそのまま別のリソースへ写すだけのパス。シェーダーもPSOも持たない。
	///
	/// 前フレームの値を残すためのコピーは、これを必要な数だけ置いて作る。
	///   深度・法線の履歴 : Depth -&gt; PrevDepth と Normal -&gt; PrevNormal の2本 = ノード2つ
	///   TAA の履歴       : AfterTAAColor -&gt; HistoryTAAColor = ノード1つ
	///
	/// 出力の名前とフォーマットはノードごとに変えられる。
	/// コピーなので、入力と出力のフォーマットと大きさは一致している必要がある
	/// </summary>
	class CopyPass : public Pass
	{
	public:
		~CopyPass() override = default;

		void SetupSlots() override;

		void Compile(const PassContext& a_context) override;
		void Update(const PassContext& a_context) override;


		void Archive(Engine::Persistence::Archive& a_arch) override;

		/// <summary>
		/// コードから組むとき用 : 出力の名前とフォーマットを決める。
		/// エディターで打ち替えるのと同じことをする
		/// </summary>
		void Configure(const std::string& a_resourceName, int a_formatIndex, bool a_isTemporal = false)
		{
			m_params.resourceName = a_resourceName;
			m_params.formatIndex = a_formatIndex;
			m_params.isTemporal = a_isTemporal;
			ApplyOutput();
		}

		//----------------------------------------------------------------------------------
		/// <summary>編集対象の値 : エディターはここだけを触る</summary>
		struct Params
		{
			// 写し先のリソース名 : ノードごとに変える
			std::string resourceName = "CopyResult";

			// 履歴として使うなら立てる。
			// 2枚持ちになり、「前フレームを読む」と宣言したピンからは1つ前の中身が読める。
			// GBufferの前フレーム(PrevDepth / PrevNormal)を作るのがこれ
			bool isTemporal = false;

			// 写し先のフォーマット。入力と揃っていないとコピーできない
			int formatIndex = 0;
		};
		Params& RefParams() { return m_params; }

		/// <summary>スロットへ出力の設定を反映する</summary>
		void ApplyOutput();

		/// <summary>選べるフォーマット : よく使うものだけ並べてある</summary>
		static const char* ToFormatName(int a_index);
		static constexpr int FORMAT_COUNT = 5;

	private:

		// 選択番号からフォーマットへ
		static DXGI_FORMAT ToFormat(int a_index);

	private:

		Params m_params = {};
	};
}
